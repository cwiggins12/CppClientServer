#include <cstring>
#include <string>
#include <fstream>
#include <iostream> 
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <sys/stat.h>
#include <cstdlib>
#include <csignal>
#include <sys/wait.h>
#include <arpa/inet.h>

using namespace std;

//global var for easy access or to avoid magic numbers for char arrays
int serverSocket = -1;
const int BUFFER_SIZE = 256;
const int PACKET_SIZE = 100;

//signal handler to far parent to reap children
void sigchldHandler(int) {
    while (waitpid(-1, nullptr, WNOHANG) > 0);
}

//checks port number arg and sets to correct type
unsigned short portCheck(char* argv[]) {
    int port;
    try {
        port = stoi(argv[1]);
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

//gets file size from file path and returns it in proper type
uint32_t getFileSize(const char* filePath) {
    struct stat fileStat;
    if (stat(filePath, &fileStat) < 0) {
        cerr << "Error getting file size or finding file from path" << endl;
        exit(EXIT_FAILURE);
    }
    return fileStat.st_size;
}

//gets file name from file path and returns it as string
string getFilename(const char* filePath) {
    string pathStr(filePath);
    size_t lastSlashPos = pathStr.find_last_of("/\\");
    if (lastSlashPos == string::npos) {
        return pathStr;
    }
    else {
        return pathStr.substr(lastSlashPos + 1);
    }
}

//create server socket and set it to listen for client connections
void createBindListenSocket(unsigned short port) {
    serverSocket = socket(AF_INET, SOCK_STREAM, 0);
    if (serverSocket < 0) {
        cerr << "Error starting socket()" << endl;
        exit(EXIT_FAILURE);
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = INADDR_ANY;
    if (bind(serverSocket, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        cerr << "Error using bind()" << endl;
        close(serverSocket);
        exit(EXIT_FAILURE);
    }
    if (listen(serverSocket, 5) < 0) {
        cerr << "Error using listen()" << endl;
        close(serverSocket);
        exit(EXIT_FAILURE);
    }
}

//base send function to check the correct amount is sent with bool return
bool baseSend(int clientSocket, const char* buff, size_t length) {
    size_t totalSent = 0;
    while (totalSent < length) {
        ssize_t sent = send(clientSocket, buff + totalSent, length - totalSent, 0);
        if (sent <= 0) return false;
        totalSent += sent;
    }
    return true;
}

//recieve each sent character of passed length and place into passed buffer while checking that proper amount is being sent, then null terminates
void baseReceive(int clientSocket, char* buff, size_t len) {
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
void recvWithLength(int clientSocket, char* buff, size_t maxLen) {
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
    baseReceive(clientSocket, buff, len);
}

//check bounds of strings, build a length prefixed message of server name, file name, and file size, then send it
void buildAndSendInfoMessage(int clientSocket, string& serverName, string& fileName, uint32_t fileSize) {
    if (serverName.size() > 255 || fileName.size() > 255) {
        cerr << "String too long to encode in 1 byte length" << endl;
        close(clientSocket);
        exit(EXIT_FAILURE);
    }
    string message;
    message += static_cast<char>(serverName.size());
    message += serverName;
    message += static_cast<char>(fileName.size());
    message += fileName;
    uint32_t sizeNet = htonl(fileSize);
    message.append(reinterpret_cast<char*>(&sizeNet), sizeof(sizeNet));
    if (!baseSend(clientSocket, message.c_str(), message.size())) {
        cerr << "Failed to send info message" << endl;
        close(clientSocket);
        exit(EXIT_FAILURE);
    }
}

//send file content at PACKET_SIZE amounts or whatever is left over  in the file with 1s precluding each packet
void sendFileContent(int clientSocket, ifstream& inFile, uint32_t fileSize) {
    int bytesSent = 0;
    char buffer[PACKET_SIZE] = { 0 };
    while (inFile) {
        inFile.read(buffer, sizeof(buffer));
        streamsize bytesRead = inFile.gcount();
        if (bytesRead > 0) {
            if (!baseSend(clientSocket, "1", 1) || !baseSend(clientSocket, buffer, bytesRead)) {
                cerr << "Failed to send file content" << endl;
                inFile.close();
                close(clientSocket);
                exit(EXIT_FAILURE);
            }
        }
        bytesSent += bytesRead;
    }
    if (bytesSent != fileSize) {
        cerr << "Failed to send correct total amount of bytes from file" << endl;
        inFile.close();
        close(clientSocket);
        exit(EXIT_FAILURE);
    }
}

//child process to handle client request
void handleClient(int clientSocket, const char* filePath, string& fileName, uint32_t fileSize, string& serverName, sockaddr_in clientAddr) {
    //place client name into buffer
    char clientName[BUFFER_SIZE] = { 0 };
    recvWithLength(clientSocket, clientName, BUFFER_SIZE - 1);
    //place query temporarily into start, then print client and server name
    char start[BUFFER_SIZE] = { 0 };
    recvWithLength(clientSocket, start, BUFFER_SIZE - 1);
    cout << "Client name: " << clientName << endl;
    cout << "Server name: " << serverName << endl;

    //call to build and send info message consisting of sever name, file name, and file size
    buildAndSendInfoMessage(clientSocket, serverName, fileName, fileSize);

    //receive start message from client and validate it
    recvWithLength(clientSocket, start, BUFFER_SIZE - 1);
    if (strcmp(start, "Start") != 0) {
        cerr << "Client did not send proper Start message" << endl;
        close(clientSocket);
        exit(EXIT_FAILURE);
    }

    //open file and validate, send its contents, then send two '0' messages to signify the end of the file to the client
    ifstream inFile(filePath, ios::binary);
    if (!inFile) {
        cerr << "Error opening file" << endl;
        close(clientSocket);
        exit(EXIT_FAILURE);
    }

    sendFileContent(clientSocket, inFile, fileSize);
    baseSend(clientSocket, "0", 1);
    baseSend(clientSocket, "0", 1);
    //if client IP can be found return confirmation message with ip, if not, print message with socket number
    char clientIP[16] = { 0 };
    if (inet_ntop(AF_INET, &clientAddr.sin_addr, clientIP, sizeof(clientAddr)) != NULL) {
        cout << "End of file sent to client IP " << clientIP << " Terminating client connection." << endl;
    }
    else {
        cout << "End of file sent to client socket number " << clientSocket << " Terminating client connection." << endl;
    }
    //close file, close socket and leave function to die
    inFile.close();
    close(clientSocket);
}

int main(int argc, char* argv[]) {
    //arg amount check
    if (argc != 3) {
        cerr << "Usage: ./server <port number> <filepath>" << endl;
        return EXIT_FAILURE;
    }

    //init signal to reap dead children
    signal(SIGCHLD, sigchldHandler);

    //validate args and set to proper types, call funcs to get the vars needed from the file
    unsigned short portNumber = portCheck(argv);
    const char* filePath = argv[2];
    string fileName = getFilename(filePath);
    uint32_t fileSize = getFileSize(filePath);
    string serverName = "Server of Cody Wiggins";

    //start listening for client requests
    createBindListenSocket(portNumber);

    //eternal parent loop
    while (true) {
        //set up a client socket to listen in and accept when they try
        sockaddr_in clientAddr;
        socklen_t len = sizeof(clientAddr);
        int clientSocket = accept(serverSocket, (sockaddr*)&clientAddr, &len);
        if (clientSocket < 0) {
            cerr << "Error using accept()" << endl;
            continue;
        }

        //fork process
        pid_t pid = fork();
        if (pid < 0) {
            cerr << "Fork failed" << endl;
            close(clientSocket);
            continue;
        }
        //in child, stop listening on server socket, handle current clients request, exit and die
        if (pid == 0) {
            close(serverSocket);
            handleClient(clientSocket, filePath, fileName, fileSize, serverName, clientAddr);
            exit(EXIT_SUCCESS);
        }
        //in parent, close client socket that child also has, loop back to listening
        else {
            close(clientSocket);
        }
    }
    close(serverSocket);
    return EXIT_SUCCESS;
}