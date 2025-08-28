#include <iostream>
#include <fstream>
#include <cstring>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <chrono>
#include <random>
#include <vector>
#include <deque>
#include "../starter_files/PacketHeader.h"
#include "../starter_files/crc32.h"

#define TIMEOUT_MS 500
#define MAX_PACKET_SIZE 1472
#define HEADER_SIZE sizeof(PacketHeader)
#define MAX_DATA_SIZE (MAX_PACKET_SIZE - HEADER_SIZE)

struct Packet {
    PacketHeader header;
    std::vector<char> data;
};

struct PacketInfo {
    Packet packet;
    std::chrono::steady_clock::time_point sent_time;
    bool acked;
    int retransmit_count;
};

void send_packet(int sockfd, const PacketHeader& header, const char* data, size_t data_len,
                const struct sockaddr* addr, socklen_t addr_len) {
    char buffer[MAX_PACKET_SIZE];
    memcpy(buffer, &header, sizeof(header));
    if (data_len > 0 && data != nullptr) {
        memcpy(buffer + sizeof(header), data, data_len);
    }
    sendto(sockfd, buffer, sizeof(header) + data_len, 0, addr, addr_len);
}

int main(int argc, char *argv[]) {
    if (argc != 6) {
        std::cerr << "Usage: " << argv[0] << " <receiver-IP> <receiver-port> <window-size> <input-file> <log>" << std::endl;
        return 1;
    }

    const char* receiver_ip = argv[1];
    int receiver_port = std::stoi(argv[2]);
    int window_size = std::stoi(argv[3]);
    const char* input_file = argv[4];
    const char* log_file = argv[5];

    std::ifstream file(input_file, std::ios::binary);
    std::ofstream log(log_file);
    if (!file.is_open() || !log.is_open()) return 1;

    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) return 1;

    struct sockaddr_in receiver_addr;
    receiver_addr.sin_family = AF_INET;
    receiver_addr.sin_port = htons(receiver_port);
    inet_pton(AF_INET, receiver_ip, &receiver_addr.sin_addr);

    // Generate random start sequence number
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> dis(1, 10000);
    unsigned int start_seqnum = dis(gen);

    // Send START packet
    PacketHeader startHeader;
    startHeader.type = 0;
    startHeader.seqNum = start_seqnum;
    startHeader.length = 0;
    startHeader.checksum = crc32(nullptr, 0);

    send_packet(sockfd, startHeader, nullptr, 0,
               (struct sockaddr*)&receiver_addr, sizeof(receiver_addr));
    log << startHeader.type << " " << startHeader.seqNum << " "
        << startHeader.length << " " << startHeader.checksum << std::endl;

    // Wait for START ACK
    bool start_acked = false;
    while (!start_acked) {
        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(sockfd, &readfds);
        struct timeval timeout;
        timeout.tv_sec = 0;
        timeout.tv_usec = TIMEOUT_MS * 1000;

        if (select(sockfd + 1, &readfds, nullptr, nullptr, &timeout) > 0) {
            PacketHeader ack;
            struct sockaddr_in from_addr;
            socklen_t from_len = sizeof(from_addr);
            recvfrom(sockfd, &ack, sizeof(ack), 0,
                    (struct sockaddr*)&from_addr, &from_len);

            log << ack.type << " " << ack.seqNum << " "
                << ack.length << " " << ack.checksum << std::endl;

            if (ack.type == 3 && ack.seqNum == start_seqnum) {
                start_acked = true;
            } else {
                send_packet(sockfd, startHeader, nullptr, 0,
                          (struct sockaddr*)&receiver_addr, sizeof(receiver_addr));
                log << startHeader.type << " " << startHeader.seqNum << " "
                    << startHeader.length << " " << startHeader.checksum << std::endl;
            }
        } else {
            send_packet(sockfd, startHeader, nullptr, 0,
                       (struct sockaddr*)&receiver_addr, sizeof(receiver_addr));
            log << startHeader.type << " " << startHeader.seqNum << " "
                << startHeader.length << " " << startHeader.checksum << std::endl;
        }
    }

    std::deque<PacketInfo> window;
    int base = 0;
    int nextseqnum = 0;
    bool file_completed = false;
    char buffer[MAX_DATA_SIZE];

    while (!file_completed || !window.empty()) {
        // Fill window
        while (static_cast<int>(window.size()) < window_size && !file_completed) {
            file.read(buffer, MAX_DATA_SIZE);
            int bytes_read = file.gcount();
            
            if (bytes_read > 0) {
                Packet packet;
                packet.header.type = 2;
                packet.header.seqNum = nextseqnum++;
                packet.header.length = bytes_read;
                packet.data.assign(buffer, buffer + bytes_read);
                packet.header.checksum = crc32(packet.data.data(), bytes_read);

                PacketInfo pkt_info;
                pkt_info.retransmit_count = 0;
                pkt_info.packet = packet;
                pkt_info.sent_time = std::chrono::steady_clock::now();
                pkt_info.acked = false;
                window.push_back(pkt_info);

                // Send packet
                send_packet(sockfd, packet.header, packet.data.data(), packet.data.size(),
                          (struct sockaddr*)&receiver_addr, sizeof(receiver_addr));
                log << packet.header.type << " " << packet.header.seqNum << " "
                    << packet.header.length << " " << packet.header.checksum << std::endl;
            }

            if (file.eof()) {
                file_completed = true;
            }
        }

        // Check for ACKs
        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(sockfd, &readfds);
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 100000;  // Reduced from 250000 to be more responsive

        if (select(sockfd + 1, &readfds, nullptr, nullptr, &tv) > 0) {
            PacketHeader ack;
            struct sockaddr_in from_addr;
            socklen_t from_len = sizeof(from_addr);
            recvfrom(sockfd, &ack, sizeof(ack), 0,
                    (struct sockaddr*)&from_addr, &from_len);

            log << ack.type << " " << ack.seqNum << " "
                << ack.length << " " << ack.checksum << std::endl;

            if (ack.type == 3) {
                // First mark all acknowledged packets
                for (auto& pkt_info : window) {
                    if (pkt_info.packet.header.seqNum <= ack.seqNum) {
                        pkt_info.acked = true;
                    }
                }
                
                // Then remove the packets from the front of the window
                while (!window.empty() && window.front().packet.header.seqNum <= ack.seqNum) {
                    window.pop_front();
                    base++;
                }
            }
        }

        // Check for timeout
        auto current_time = std::chrono::steady_clock::now();
        bool need_retransmit = false;
        for (auto& pkt_info : window) {
            auto pkt_elapsed = std::chrono::duration_cast<std::chrono::milliseconds>
                            (current_time - pkt_info.sent_time).count();
            unsigned int timeout = TIMEOUT_MS * (1 << std::min(pkt_info.retransmit_count, 3));
            if (pkt_elapsed >= timeout && !pkt_info.acked) {
                pkt_info.retransmit_count++;
                need_retransmit = true;
                send_packet(sockfd, pkt_info.packet.header, 
                          pkt_info.packet.data.data(), pkt_info.packet.data.size(),
                          (struct sockaddr*)&receiver_addr, sizeof(receiver_addr));
                pkt_info.sent_time = current_time;
                log << pkt_info.packet.header.type << " " << pkt_info.packet.header.seqNum
                    << " " << pkt_info.packet.header.length << " "
                    << pkt_info.packet.header.checksum << std::endl;
            }
        }

        if (need_retransmit) {
            usleep(50000);  // Wait 50ms after retransmission
        }
    }

    // Send END packet
    PacketHeader endHeader;
    endHeader.type = 1;
    endHeader.seqNum = start_seqnum;
    endHeader.length = 0;
    endHeader.checksum = crc32(nullptr, 0);

    bool end_acked = false;
    while (!end_acked) {
        send_packet(sockfd, endHeader, nullptr, 0,
                   (struct sockaddr*)&receiver_addr, sizeof(receiver_addr));
        log << endHeader.type << " " << endHeader.seqNum << " "
            << endHeader.length << " " << endHeader.checksum << std::endl;

        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(sockfd, &readfds);
        struct timeval timeout;
        timeout.tv_sec = 0;
        timeout.tv_usec = TIMEOUT_MS * 1000;

        if (select(sockfd + 1, &readfds, nullptr, nullptr, &timeout) > 0) {
            PacketHeader ack;
            struct sockaddr_in from_addr;
            socklen_t from_len = sizeof(from_addr);
            recvfrom(sockfd, &ack, sizeof(ack), 0,
                    (struct sockaddr*)&from_addr, &from_len);
            
            log << ack.type << " " << ack.seqNum << " "
                << ack.length << " " << ack.checksum << std::endl;

            if (ack.type == 3 && ack.seqNum == start_seqnum) {
                end_acked = true;
            }
        }
    }

    close(sockfd);
    file.close();
    log.close();
    return 0;
}