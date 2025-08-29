#include <cstring>
#include <string>
#include <iostream> 
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <cstdlib>

using namespace std;

//global var to avoid passing it as an argument in most of the functions
int clientSocket = -1;
const int PACKET_SIZE = 100;

//checks port number arg and sets to correct type
unsigned short portCheck(const char* portArg) {
    int port;
    try {
        port = stoi(portArg);
        if (port < 1 || port > 65535) {
            cerr << "Out of bounds port number argument" << endl;
            exit(EXIT_FAILURE);
        }
    }
    catch (const exception& e) {
        cerr << "Invalid port number argument: " << e.what() << endl;
        exit(EXIT_FAILURE);
    }
    return static_cast<unsigned short>(port);
}

//create socket with error handling
void createClientSocket() {
    clientSocket = socket(AF_INET, SOCK_STREAM, 0);
    if (clientSocket < 0) {
        cerr << "Error starting socket" << endl;
        exit(EXIT_FAILURE);
    }
}

//check ip for validity and place it into serverAddress sock struct
void ipCheckAndPlace(sockaddr_in& serverAddress, const char* serverIP) {
    if (inet_pton(AF_INET, serverIP, &serverAddress.sin_addr) <= 0) {
        cerr << "Invalid server IP address argument" << endl;
        close(clientSocket);
        exit(EXIT_FAILURE);
    }
}

//create sockaddr struct and connect to server
void connectToServer(const char* serverIP, unsigned short serverPort) {
    sockaddr_in serverAddress{};
    serverAddress.sin_family = AF_INET;
    serverAddress.sin_port = htons(serverPort);
    ipCheckAndPlace(serverAddress, serverIP);
    if (connect(clientSocket, (struct sockaddr*)&serverAddress, sizeof(serverAddress)) < 0) {
        cerr << "Error on connect call" << endl;
        close(clientSocket);
        exit(EXIT_FAILURE);
    }
}

//send with a check to ensure correct amount of bytes are sent
bool baseSend(int socket, const char* buffer, size_t length) {
    size_t totalSent = 0;
    while (totalSent < length) {
        ssize_t sent = send(socket, buffer + totalSent, length - totalSent, 0);
        if (sent <= 0) return false;
        totalSent += sent;
    }
    return true;
}

//build message of client name and hardcoded query type with length prefixes. Then send with error handling
void sendInitialMessage(const string& clientName) {
    string query = "Query file name";
    if (clientName.size() > 255 || query.size() > 255) {
        cerr << "String too long to long for protocol. Limit is 255 bytes" << endl;
        close(clientSocket);
        exit(EXIT_FAILURE);
    }
    string message;
    message += static_cast<char>(clientName.size());
    message += clientName;
    message += static_cast<char>(query.size());
    message += query;
    if (!baseSend(clientSocket, message.c_str(), message.size())) {
        cerr << "Failed to send initial message" << endl;
        close(clientSocket);
        exit(EXIT_FAILURE);
    }
}

//recieve each sent character of passed length and place into passed buffer while checking that proper amount is being sent, then null terminates
void baseReceive(char* buff, size_t len) {
    size_t total = 0;
    while (total < len) {
        ssize_t received = recv(clientSocket, buff + total, len - total, 0);
        if (received <= 0) {
            cerr << "Failed to receive message content" << endl;
            close(clientSocket);
            exit(EXIT_FAILURE);
        }
        total += received;
    }
    buff[len] = '\0';
}

//recv function to get length as first character in ascii value with error handling. Then calls above recieve function
void recvWithLength(char* buff, size_t maxLen) {
    char len;
    if (recv(clientSocket, &len, 1, 0) <= 0) {
        cerr << "Failed to receive length byte" << endl;
        close(clientSocket);
        exit(EXIT_FAILURE);
    }
    if ((unsigned char)len > maxLen - 1) {
        cerr << "Received string too long for buffer" << endl;
        close(clientSocket);
        exit(EXIT_FAILURE);
    }
    baseReceive(buff, len);
}

//generate and send start message with error handling
void sendStart() {
    string message = "";
    message += static_cast<char>(5);
    message += "Start";
    if (!baseSend(clientSocket, message.c_str(), message.size())) {
        cerr << "Failed to send start message" << endl;
        close(clientSocket);
        exit(EXIT_FAILURE);
    }
}

//receives the 0 or 1 signals during file transmission. Will read the second 0 and returns false to break file loop
bool recvSignal() {
    char signal;
    if (recv(clientSocket, &signal, 1, 0) <= 0) {
        cerr << "No signal bit received" << endl;
        close(clientSocket);
        exit(EXIT_FAILURE);
    }
    if (signal == '0') {
        char zero;
        if (recv(clientSocket, &zero, 1, 0) <= 0 || zero != '0') {
            cerr << "Received incorrect end signal" << endl;
            close(clientSocket);
            exit(EXIT_FAILURE);
        }
        if (zero == '0') {
            return false;
        }
        else {
            cerr << "Received incorrect end signal" << endl;
            close(clientSocket);
            exit(EXIT_FAILURE);
        }
    }
    return true;
}

//inits a buffer, iterator, and recv int. Checks file size to ensure amount of 100 byte packets and any possible leftover packet to check the sizes on reception
//loop: receives signal with above function, receives either 100 or leftover packet amount
void readFileLoop(uint32_t fileSize) {
    char buffer[PACKET_SIZE + 1];
    int received = 0;
    int i = 0;
    int loopAmt = fileSize / PACKET_SIZE;
    int leftover = fileSize % PACKET_SIZE;
    size_t size = PACKET_SIZE;
    if (leftover != 0) {
        loopAmt++;
    }
    while (i <= loopAmt) {
        if (!recvSignal()) {
            break;
        }
        if (i == loopAmt - 1 && leftover != 0) {
            size = leftover;
        }
        baseReceive(buffer, size);
        cout << buffer;
        i++;
    }
}

int main(int argc, char* argv[]) {
    //arg count check
    if (argc != 3) {
        cerr << "Usage: ./client <server IP> <server port #>" << endl;
        return EXIT_FAILURE;
    }

    //call to validate port arg
    unsigned short port = portCheck(argv[2]);

    //call to create client, validate server IP arg, and connect to server
    createClientSocket();
    connectToServer(argv[1], port);

    //hardcoded client name and call to send initial message of client name and query file name
    string clientName = "Cody Wiggins";
    sendInitialMessage(clientName);

    //print own name, recv and print server name, recv and print file name. All recvs with error handling in above functions
    cout << "Client name: " << clientName << endl;
    char buff[256];
    recvWithLength(buff, 255);
    cout << "Server name: " << buff << endl;
    recvWithLength(buff, 255);
    cout << "File name: " << buff << endl;

    //recv and validate file size, convert from network byte order to host byte order, then print 
    uint32_t fileSizeNet;
    if (recv(clientSocket, &fileSizeNet, sizeof(fileSizeNet), 0) != sizeof(fileSizeNet)) {
        cerr << "Failed to receive file size" << endl;
        close(clientSocket);
        exit(EXIT_FAILURE);
    }
    uint32_t fileSize = ntohl(fileSizeNet);
    cout << "File size: " << fileSize << endl;

    //send start message, then read file contents from server until reception of two '0's, print completion statement, and close
    sendStart();
    readFileLoop(fileSize);
    cout << "\nEnd of file reached. Terminating connection." << endl;
    close(clientSocket);
    return EXIT_SUCCESS;
}