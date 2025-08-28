#include <iostream>
#include <fstream>
#include <cstring>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <vector>
#include <map>
#include "../starter_files/PacketHeader.h"
#include "../starter_files/crc32.h"

#define MAX_PACKET_SIZE 1472
#define MAX_BUFFER_SIZE 65536

struct BufferedPacket {
    std::vector<char> data;
    bool received;
};

int main(int argc, char *argv[]) {
    if (argc != 5) {
        std::cerr << "Usage: " << argv[0] << " <port-num> <window-size> <output-dir> <log>" << std::endl;
        return 1;
    }

    int port_num = std::stoi(argv[1]);
    int window_size = std::stoi(argv[2]);
    std::string output_dir = argv[3];
    if (output_dir.back() != '/') output_dir += '/';
    const char* log_file = argv[4];

    std::ofstream log(log_file);
    if (!log.is_open()) return 1;

    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) return 1;

    // Set larger buffer size
    int rcvbuf = MAX_BUFFER_SIZE;
    setsockopt(sockfd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));

    struct sockaddr_in receiver_addr;
    receiver_addr.sin_family = AF_INET;
    receiver_addr.sin_port = htons(port_num);
    receiver_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(sockfd, (struct sockaddr*)&receiver_addr, sizeof(receiver_addr)) < 0) return 1;

    std::map<int, BufferedPacket> receive_buffer;
    int expected_seqnum = 0;
    int last_received = -1;
    unsigned int start_seqnum = 0;
    bool got_start = false;

    std::ofstream outfile(output_dir + "FILE-0.out", std::ios::binary);
    if (!outfile.is_open()) return 1;

    struct sockaddr_in sender_addr;
    socklen_t sender_len = sizeof(sender_addr);
    char combined_buffer[MAX_PACKET_SIZE];

    while (true) {
        // Receive both header and data in one call
        int recv_len = recvfrom(sockfd, combined_buffer, MAX_PACKET_SIZE, 0,
                               (struct sockaddr*)&sender_addr, &sender_len);
        
        if (recv_len < sizeof(PacketHeader)) continue;

        PacketHeader* header = (PacketHeader*)combined_buffer;
        char* data_portion = combined_buffer + sizeof(PacketHeader);
        int data_len = recv_len - sizeof(PacketHeader);

        // Log the received packet
        log << header->type << " " << header->seqNum << " "
            << header->length << " " << header->checksum << std::endl;

        // Handle START packet
        if (header->type == 0 && !got_start) {
            start_seqnum = header->seqNum;
            got_start = true;
            expected_seqnum = 0;

            PacketHeader ack;
            ack.type = 3;
            ack.seqNum = start_seqnum;
            ack.length = 0;
            ack.checksum = crc32(nullptr, 0);
            sendto(sockfd, &ack, sizeof(ack), 0, (struct sockaddr*)&sender_addr, sender_len);
            log << ack.type << " " << ack.seqNum << " "
                << ack.length << " " << ack.checksum << std::endl;
            continue;
        }

        // Handle END packet
        if (header->type == 1 && got_start && header->seqNum == start_seqnum) {
            PacketHeader ack;
            ack.type = 3;
            ack.seqNum = header->seqNum;
            ack.length = 0;
            ack.checksum = crc32(nullptr, 0);
            sendto(sockfd, &ack, sizeof(ack), 0, (struct sockaddr*)&sender_addr, sender_len);
            log << ack.type << " " << ack.seqNum << " "
                << ack.length << " " << ack.checksum << std::endl;
            break;
        }

        // Ignore non-DATA packets or packets before START
        if (header->type != 2 || !got_start) continue;

        // Check if packet is within window
        if (header->seqNum >= expected_seqnum + window_size) {
            // Send ACK for last received packet
            PacketHeader ack;
            ack.type = 3;
            ack.seqNum = last_received;
            ack.length = 0;
            ack.checksum = crc32(nullptr, 0);
            sendto(sockfd, &ack, sizeof(ack), 0, (struct sockaddr*)&sender_addr, sender_len);
            log << ack.type << " " << ack.seqNum << " "
                << ack.length << " " << ack.checksum << std::endl;
            continue;
        }

        // Verify data length and checksum
        if (data_len != header->length || 
            crc32(data_portion, header->length) != header->checksum) {
            // Send ACK for last received packet
            PacketHeader ack;
            ack.type = 3;
            ack.seqNum = last_received;
            ack.length = 0;
            ack.checksum = crc32(nullptr, 0);
            sendto(sockfd, &ack, sizeof(ack), 0, (struct sockaddr*)&sender_addr, sender_len);
            log << ack.type << " " << ack.seqNum << " "
                << ack.length << " " << ack.checksum << std::endl;
            continue;
        }

        // Store packet if it's in window
        if (header->seqNum >= expected_seqnum) {
            BufferedPacket packet;
            packet.data.assign(data_portion, data_portion + header->length);
            packet.received = true;
            receive_buffer[header->seqNum] = packet;
        }

        // Write consecutive packets
        bool wrote_packets = false;
        while (receive_buffer.count(expected_seqnum) > 0) {
            const auto& packet = receive_buffer[expected_seqnum];
            if (packet.received) {
                outfile.write(packet.data.data(), packet.data.size());
                outfile.flush();
                last_received = expected_seqnum;
                receive_buffer.erase(expected_seqnum);
                expected_seqnum++;
                wrote_packets = true;
            } else {
                break;
            }
        }

        // Send cumulative ACK
        PacketHeader ack;
        ack.type = 3;
        ack.seqNum = last_received;
        ack.length = 0;
        ack.checksum = crc32(nullptr, 0);
        sendto(sockfd, &ack, sizeof(ack), 0, (struct sockaddr*)&sender_addr, sender_len);
        log << ack.type << " " << ack.seqNum << " "
            << ack.length << " " << ack.checksum << std::endl;

        // Only send duplicate ACK if we received an out-of-order packet and didn't write any packets
        if (!wrote_packets && header->seqNum != expected_seqnum) {
            sendto(sockfd, &ack, sizeof(ack), 0, (struct sockaddr*)&sender_addr, sender_len);
            log << ack.type << " " << ack.seqNum << " "
                << ack.length << " " << ack.checksum << std::endl;
        }
    }

    close(sockfd);
    outfile.close();
    log.close();
    return 0;
}