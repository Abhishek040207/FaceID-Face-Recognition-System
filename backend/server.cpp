#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <map>
#include <filesystem>
#include <thread>
#include <mutex>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <opencv2/opencv.hpp>
#include <opencv2/face.hpp>
namespace fs = std::filesystem;
const int SERVER_PORT = 8080;
const int MAX_CONNECTIONS = 10;
const double LBPH_THRESHOLD = 80.0;
const std::string DATASET_DIR = "../dataset";
const std::string USERS_FILE = "../user_data/users.json";
const std::string CASCADE_FILE = "/usr/share/opencv4/haarcascades/haarcascade_frontalface_default.xml";
std::mutex gMutex;
cv::CascadeClassifier gFaceDetector;
cv::Ptr<cv::face::LBPHFaceRecognizer> gRecognizer = cv::face::LBPHFaceRecognizer::create();
struct UserInfo { std::string name; int age; std::string dept; };
std::map<int, UserInfo> gUsers;
bool gIsTrained = false;
std::string base64Decode(const std::string& encoded) {
    const std::string chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string decoded;
    int val = 0, bits = -8;
    for (unsigned char c : encoded) {
        if (c == '=') break;
        if (c == '\n' || c == '\r') continue;
        int pos = (int)chars.find(c);
        if (pos == (int)std::string::npos) continue;
        val = (val << 6) + pos;
        bits += 6;
        if (bits >= 0) { decoded += (char)((val >> bits) & 0xFF); bits -= 8; }
    }
    return decoded;
}
std::string extractJsonString(const std::string& json, const std::string& key) {
    std::string searchKey = "\"" + key + "\":\"";
    size_t start = json.find(searchKey);
    if (start != std::string::npos) {
        start += searchKey.size();
        size_t end = json.find("\"", start);
        if (end != std::string::npos) return json.substr(start, end - start);
    }
    searchKey = "\"" + key + "\":";
    start = json.find(searchKey);
    if (start != std::string::npos) {
        start += searchKey.size();
        size_t end = json.find_first_of(",}\n", start);
        if (end != std::string::npos) return json.substr(start, end - start);
    }
    return "";
}
void loadUsers() {
    std::ifstream file(USERS_FILE);
    if (!file.is_open()) { std::cout << "[INFO] No users file. Starting fresh.\n"; return; }
    std::string json((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();
    size_t pos = 0;
    while ((pos = json.find('{', pos)) != std::string::npos) {
        size_t end = json.find('}', pos);
        if (end == std::string::npos) break;
        std::string obj = json.substr(pos, end - pos + 1);
        std::string labelStr = extractJsonString(obj, "label");
        std::string name = extractJsonString(obj, "name");
        std::string ageStr = extractJsonString(obj, "age");
        std::string dept = extractJsonString(obj, "dept");
        if (!labelStr.empty() && !name.empty()) {
            int label = std::stoi(labelStr);
            int age = ageStr.empty() ? 0 : std::stoi(ageStr);
            gUsers[label] = {name, age, dept};
            std::cout << "[INFO] Loaded: " << name << "\n";
        }
        pos = end + 1;
    }
}
void saveUsers() {
    fs::create_directories("../user_data");
    std::ofstream file(USERS_FILE);
    if (!file.is_open()) { std::cerr << "[ERROR] Cannot write users.json\n"; return; }
    file << "[\n";
    bool first = true;
    for (auto& [label, user] : gUsers) {
        if (!first) file << ",\n";
        file << "  {\"label\":" << label << ",\"name\":\"" << user.name
             << "\",\"age\":" << user.age << ",\"dept\":\"" << user.dept << "\"}";
        first = false;
    }
    file << "\n]\n";
    file.close();
}
void trainRecognizer() {
    std::vector<cv::Mat> images;
    std::vector<int> labels;
    if (!fs::exists(DATASET_DIR)) { gIsTrained = false; return; }
    for (auto& labelDir : fs::directory_iterator(DATASET_DIR)) {
        if (!labelDir.is_directory()) continue;
        int label = -1;
        try { label = std::stoi(labelDir.path().filename().string()); } catch (...) { continue; }
        for (auto& imgFile : fs::directory_iterator(labelDir.path())) {
            std::string ext = imgFile.path().extension().string();
            if (ext != ".jpg" && ext != ".jpeg" && ext != ".png") continue;
            cv::Mat img = cv::imread(imgFile.path().string(), cv::IMREAD_GRAYSCALE);
            if (img.empty()) continue;
            cv::Mat resized;
            cv::resize(img, resized, cv::Size(100, 100));
            images.push_back(resized);
            labels.push_back(label);
        }
    }
    if (images.empty()) { gIsTrained = false; return; }
    gRecognizer->train(images, labels);
    gIsTrained = true;
    std::cout << "[INFO] Trained on " << images.size() << " images.\n";
}
bool detectFace(const cv::Mat& gray, cv::Rect& faceRect) {
    std::vector<cv::Rect> faces;
    gFaceDetector.detectMultiScale(gray, faces, 1.1, 5, 0, cv::Size(30, 30));
    if (faces.empty()) return false;
    faceRect = *std::max_element(faces.begin(), faces.end(),
        [](const cv::Rect& a, const cv::Rect& b) { return a.area() < b.area(); });
    return true;
}
std::string handleRecognize(const std::string& imageB64) {
    std::string raw = base64Decode(imageB64);
    if (raw.empty()) return "{\"status\":\"error\",\"message\":\"Decode failed\"}";
    std::vector<uchar> buf(raw.begin(), raw.end());
    cv::Mat img = cv::imdecode(buf, cv::IMREAD_COLOR);
    if (img.empty()) return "{\"status\":\"error\",\"message\":\"Bad image\"}";
    cv::Mat gray;
    cv::cvtColor(img, gray, cv::COLOR_BGR2GRAY);
    cv::equalizeHist(gray, gray);
    cv::Rect faceRect;
    if (!detectFace(gray, faceRect)) return "{\"status\":\"no_face\"}";
    std::string fc = ",\"face_x\":" + std::to_string(faceRect.x) +
                     ",\"face_y\":" + std::to_string(faceRect.y) +
                     ",\"face_w\":" + std::to_string(faceRect.width) +
                     ",\"face_h\":" + std::to_string(faceRect.height);
    if (!gIsTrained || gUsers.empty()) return "{\"status\":\"unknown\"" + fc + "}";
    cv::Mat faceROI = gray(faceRect), faceResized;
    cv::resize(faceROI, faceResized, cv::Size(100, 100));
    int label; double confidence;
    gRecognizer->predict(faceResized, label, confidence);
    std::cout << "[RECOGNIZE] label=" << label << " conf=" << confidence << "\n";
    if (confidence < LBPH_THRESHOLD && gUsers.count(label)) {
        UserInfo& u = gUsers[label];
        int pct = std::max(0, (int)(100 - confidence));
        return "{\"status\":\"recognized\"" + fc +
               ",\"name\":\"" + u.name + "\",\"age\":" + std::to_string(u.age) +
               ",\"dept\":\"" + u.dept + "\",\"confidence\":" + std::to_string(pct) + "}";
    }
    return "{\"status\":\"unknown\"" + fc + "}";
}
std::string handleRegister(const std::string& body) {
    std::string imageB64 = extractJsonString(body, "image");
    std::string name = extractJsonString(body, "name");
    std::string ageStr = extractJsonString(body, "age");
    std::string dept = extractJsonString(body, "dept");
    if (imageB64.empty() || name.empty() || ageStr.empty() || dept.empty())
        return "{\"status\":\"error\",\"message\":\"Missing fields\"}";
    int age = std::stoi(ageStr);
    std::string raw = base64Decode(imageB64);
    std::vector<uchar> buf(raw.begin(), raw.end());
    cv::Mat img = cv::imdecode(buf, cv::IMREAD_COLOR);
    if (img.empty()) return "{\"status\":\"error\",\"message\":\"Bad image\"}";
    cv::Mat gray;
    cv::cvtColor(img, gray, cv::COLOR_BGR2GRAY);
    cv::equalizeHist(gray, gray);
    cv::Rect faceRect;
    if (!detectFace(gray, faceRect))
        return "{\"status\":\"error\",\"message\":\"No face detected\"}";
    int newLabel = gUsers.empty() ? 0 : gUsers.rbegin()->first + 1;
    std::string labelDir = DATASET_DIR + "/" + std::to_string(newLabel);
    fs::create_directories(labelDir);
    cv::Mat faceCrop = gray(faceRect), faceResized;
    cv::resize(faceCrop, faceResized, cv::Size(100, 100));
    cv::imwrite(labelDir + "/face_0.jpg", faceResized);
    cv::imwrite(labelDir + "/original.jpg", img);
    gUsers[newLabel] = {name, age, dept};
    saveUsers();
    trainRecognizer();
    std::cout << "[REGISTER] Registered: " << name << "\n";
    return "{\"status\":\"ok\",\"label\":" + std::to_string(newLabel) + "}";
}
std::string parseHttpBody(const std::string& req) {
    size_t pos = req.find("\r\n\r\n");
    return (pos == std::string::npos) ? "" : req.substr(pos + 4);
}
std::string getHttpPath(const std::string& req) {
    size_t s = req.find(' '); if (s == std::string::npos) return "";
    s++;
    size_t e = req.find(' ', s); if (e == std::string::npos) return "";
    return req.substr(s, e - s);
}
std::string buildResponse(int code, const std::string& body) {
    return "HTTP/1.1 " + std::to_string(code) + " OK\r\n"
           "Content-Type: application/json\r\n"
           "Content-Length: " + std::to_string(body.size()) + "\r\n"
           "Access-Control-Allow-Origin: *\r\n"
           "Access-Control-Allow-Methods: POST, OPTIONS\r\n"
           "Access-Control-Allow-Headers: Content-Type\r\n"
           "Connection: close\r\n\r\n" + body;
}
void handleClient(int clientSocket) {
    std::string request;
    int contentLength = 0;
    bool headersComplete = false;
    char chunk[4096];
    ssize_t n;
    while ((n = recv(clientSocket, chunk, sizeof(chunk)-1, 0)) > 0) {
        chunk[n] = '\0';
        request += std::string(chunk, n);
        if (!headersComplete) {
            size_t he = request.find("\r\n\r\n");
            if (he != std::string::npos) {
                headersComplete = true;
                size_t cp = request.find("Content-Length: ");
                if (cp != std::string::npos) {
                    cp += 16;
                    size_t ce = request.find("\r\n", cp);
                    contentLength = std::stoi(request.substr(cp, ce - cp));
                }
            }
        }
        if (headersComplete) {
            size_t he = request.find("\r\n\r\n");
            if ((int)request.size() - (int)(he + 4) >= contentLength) break;
        }
    }
    if (request.empty()) { close(clientSocket); return; }
    std::string path = getHttpPath(request);
    std::string response;
    std::cout << "[HTTP] " << path << "\n";
    if (request.substr(0,7) == "OPTIONS") {
        response = buildResponse(200, "");
    } else if (path == "/recognize") {
        std::string body = parseHttpBody(request);
        std::string img = extractJsonString(body, "image");
        std::lock_guard<std::mutex> lock(gMutex);
        response = buildResponse(200, handleRecognize(img));
    } else if (path == "/register") {
        std::string body = parseHttpBody(request);
        std::lock_guard<std::mutex> lock(gMutex);
        response = buildResponse(200, handleRegister(body));
    } else {
        response = buildResponse(404, "{\"status\":\"error\",\"message\":\"Not found\"}");
    }
    send(clientSocket, response.c_str(), response.size(), 0);
    close(clientSocket);
}
int main() {
    std::cout << "FaceID Backend Server (Linux)\n";
    std::cout << "Port: 8080\n\n";
    if (!gFaceDetector.load(CASCADE_FILE)) {
        std::cerr << "[ERROR] Cannot load Haar cascade: " << CASCADE_FILE << "\n";
        return 1;
    }
    std::cout << "[INFO] Haar cascade loaded OK\n";
    fs::create_directories(DATASET_DIR);
    fs::create_directories("../user_data");
    loadUsers();
    trainRecognizer();
    int serverSock = socket(AF_INET, SOCK_STREAM, 0);
    if (serverSock < 0) { std::cerr << "[ERROR] socket() failed\n"; return 1; }
    int opt = 1;
    setsockopt(serverSock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(SERVER_PORT);
    addr.sin_addr.s_addr = INADDR_ANY;
    if (bind(serverSock, (sockaddr*)&addr, sizeof(addr)) < 0) {
        std::cerr << "[ERROR] bind() failed on port " << SERVER_PORT << "\n"; return 1;
    }
    listen(serverSock, MAX_CONNECTIONS);
    std::cout << "[INFO] Server running at http://localhost:8080\n";
    std::cout << "[INFO] Open browser at http://localhost:5500\n\n";
    while (true) {
        sockaddr_in clientAddr{};
        socklen_t clientLen = sizeof(clientAddr);
        int clientSock = accept(serverSock, (sockaddr*)&clientAddr, &clientLen);
        if (clientSock < 0) continue;
        std::thread([clientSock]() { handleClient(clientSock); }).detach();
    }
    close(serverSock);
    return 0;
}