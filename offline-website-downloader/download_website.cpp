#define _CRT_SECURE_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <conio.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <regex>
#include <set>
#include <sstream>
#include <string>

#pragma comment(lib, "ws2_32.lib")

using namespace std;
namespace fs = std::filesystem;
using Clock = chrono::steady_clock;

struct ParsedUrl {
    string host; //保存主機
    string path; //保存路徑
};

struct DownloadConfig {
    string output_dir; 
    string extension_filter; //附檔名篩選
    int max_depth = 1; //搜尋遞迴深度
    bool allow_external = false; //允許搜尋外部網站
    bool resume_download = true; //選擇續傳模式
    long long max_size_bytes = 0;//檔案門檻大小
};

struct DownloadStats {
    long long downloaded_files = 0;
    long long downloaded_bytes = 0;
};

volatile bool g_stop_requested = false; //停止旗標

bool parseHttpUrl(const string& raw_url, ParsedUrl& out_url) {//prefix:http://
    const string prefix = "http://";//prefix:http://
    if (raw_url.rfind(prefix, 0) != 0) {
        return false;
    }
    string rest = raw_url.substr(prefix.size());//找中間的/ 前host後path 沒/ 整段host
    size_t slash_pos = rest.find('/');
    if (slash_pos == string::npos) {
        out_url.host = rest;
        out_url.path = "/";
    } else {
        out_url.host = rest.substr(0, slash_pos);
        out_url.path = rest.substr(slash_pos);
    }
    return !out_url.host.empty();
}

string toLowerCase(string text) {//字母換成小寫，避免比對失敗
    transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) {
        return static_cast<char>(tolower(ch));
    });
    return text;
}

string sanitizeLocalPath(string url_path) {
    size_t query_pos = url_path.find('?');//移除?後的網址參數
    if (query_pos != string::npos) {
        url_path = url_path.substr(0, query_pos);
    }
    if (url_path.empty() || url_path == "/") {//首頁/改成index
        return "index.html";
    }
    while (!url_path.empty() && url_path.front() == '/') {//移開頭/
        url_path.erase(url_path.begin());
    }
    for (char& ch : url_path) {
        if (ch == ':' || ch == '*' || ch == '?' || ch == '<' ||
            ch == '>' || ch == '|' || ch == '\\') {
            ch = '_';
        }
    }
    if (!url_path.empty() && url_path.back() == '/') {//結尾加index
        url_path += "index.html";
    }
    return url_path;
}

bool isExtensionAllowed(const string& local_path, const string& filter_spec) {
    if (filter_spec.empty() || filter_spec == "*") { //檢查副檔名的篩選
        return true;
    }
    string ext = toLowerCase(fs::path(local_path).extension().string());
    string normalized_filter = toLowerCase(filter_spec);
    stringstream ss(normalized_filter);
    string token;
    while (getline(ss, token, ',')) {
        token.erase(0, token.find_first_not_of(" \t"));
        token.erase(token.find_last_not_of(" \t") + 1);
        if (token.empty()) {
            continue;
        }
        if (token.front() != '.') {
            token = "." + token;
        }
        if (token == ext) {
            return true;
        }
    }
    return false;
}

bool checkStopKey() { //讀Q鍵
    if (_kbhit()) {
        int ch = _getch();
        if (ch == 'q' || ch == 'Q') {
            g_stop_requested = true;
            return true;
        }
    }
    return g_stop_requested;
}

string getHeaderValue(const string& headers, const string& header_name) { //讀http標頭
    string line;
    stringstream ss(headers);
    string target_prefix = toLowerCase(header_name) + ":";
    while (getline(ss, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        string lower_line = toLowerCase(line);
        if (lower_line.rfind(target_prefix, 0) == 0) {
            string val = line.substr(target_prefix.size());
            size_t first_non_space = val.find_first_not_of(" \t");
            return (first_non_space == string::npos) ? "" : val.substr(first_non_space);
        }
    }
    return "";
}

string formatBytes(long long byte_count) { //1024變1KB
    const char* units[] = {"B", "KB", "MB", "GB"};
    double value = static_cast<double>(byte_count);
    int unit_idx = 0;
    while (value >= 1024.0 && unit_idx < 3) {
        value /= 1024.0;
        ++unit_idx;
    }
    ostringstream oss;
    oss << fixed << setprecision(unit_idx > 0 ? 1 : 0) << value << units[unit_idx];
    return oss.str();
}

bool sendHttpGetRequest(const string& host,
                        const string& path,
                        const string& range_start,
                        string& raw_response) {
    addrinfo hints{};
    addrinfo* addr_result = nullptr;
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(host.c_str(), "80", &hints, &addr_result) != 0) { //查詢 host 對應的網路位址
        return false;
    }

    SOCKET sock = socket(addr_result->ai_family, addr_result->ai_socktype, addr_result->ai_protocol);
    if (sock == INVALID_SOCKET) { //建立TCP Socket
        freeaddrinfo(addr_result);
        return false;
    }

    if (connect(sock, addr_result->ai_addr, static_cast<int>(addr_result->ai_addrlen)) == SOCKET_ERROR) {
        closesocket(sock); //連線網站伺服器
        freeaddrinfo(addr_result);
        return false;
    }

    string request = "GET " + path + " HTTP/1.1\r\n" //送出的request
                     "Host: " + host + "\r\n"
                     "Connection: close\r\n"
                     "User-Agent: CN-Offline-Downloader/1.0\r\n";
    if (!range_start.empty()) {
        request += "Range: bytes=" + range_start + "-\r\n";
    }
    request += "\r\n";

    send(sock, request.c_str(), static_cast<int>(request.size()), 0); //request回傳給伺服器

    char buffer[8192];
    int received = 0;
    while ((received = recv(sock, buffer, sizeof(buffer), 0)) > 0) { //分批接受回應
        raw_response.append(buffer, received);
        if (checkStopKey()) { //檢查Q
            break;
        }
    }

    closesocket(sock);
    freeaddrinfo(addr_result);
    return !raw_response.empty();
}

bool downloadBinaryResource(const string& host, //決定本機檔案路徑，檢查副檔名，進度百分比 = 已完成位元組數 ÷ 預計總位元組數 × 100%
                            const string& path,
                            const DownloadConfig& config,
                            DownloadStats& stats) {
    string local_rel_path = sanitizeLocalPath(path);
    if (!isExtensionAllowed(local_rel_path, config.extension_filter)) {
        return true;
    }

    fs::path out_file = fs::path(config.output_dir) / local_rel_path;//output+/+images/cat.jpg
    fs::create_directories(out_file.parent_path());

    long long existing_size = fs::exists(out_file) ? static_cast<long long>(fs::file_size(out_file)) : 0;
    if (existing_size > 0 && !config.resume_download) { //檢查是否已有同名檔案
        fs::remove(out_file);
        existing_size = 0;
    }

    string raw_response;//原本有舊檔嘗試續傳，失敗改成完整下載
    cout << "\n[下載中] http://" << host << path << "\n";
    if (!sendHttpGetRequest(host, path, existing_size > 0 ? to_string(existing_size) : "", raw_response)) {
        if (existing_size > 0) {
            fs::remove(out_file);
            existing_size = 0;
            raw_response.clear();
            if (!sendHttpGetRequest(host, path, "", raw_response)) {
                return false;
            }
        } else {
            return false;
        }
    }

    size_t header_end = raw_response.find("\r\n\r\n");//把 HTTP 標頭和檔案內容分開
    if (header_end == string::npos) {
        return false;
    }

    string headers = raw_response.substr(0, header_end);
    string body = raw_response.substr(header_end + 4);

    if (headers.find("416") != string::npos && existing_size > 0) {//416 表示伺服器無法提供要求的 Range 範圍
        fs::remove(out_file);
        existing_size = 0;
        raw_response.clear();
        if (!sendHttpGetRequest(host, path, "", raw_response)) {
            return false;
        }
        header_end = raw_response.find("\r\n\r\n");
        if (header_end == string::npos) {
            return false;
        }
        headers = raw_response.substr(0, header_end);
        body = raw_response.substr(header_end + 4);
    }

    bool is_partial = headers.find("206") != string::npos;//206 通常表示伺服器回傳了所要求的部分內容
    if (existing_size > 0 && !is_partial) {
        existing_size = 0;
        fs::remove(out_file);
    }

    long long content_length = 0;//取得長度、檢查大小門檻
    try {
        string cl_str = getHeaderValue(headers, "Content-Length");
        if (!cl_str.empty()) {
            content_length = stoll(cl_str);
        }
    } catch (...) {
        content_length = 0;
    }

    long long total_expected = existing_size + content_length;//檔案預估總大小是否「小於」設定的大小下限
    if (config.max_size_bytes > 0 &&
    total_expected < config.max_size_bytes) {
    cout << "略過：檔案小於設定大小下限\n";
    return true;

    }

    ofstream ofs(out_file, existing_size > 0 ? (ios::binary | ios::app) : ios::binary);
    if (!ofs) {
        return false;//開啟檔案準備寫入
    }

    long long completed_bytes = existing_size;
    auto start_time = Clock::now();

    for (size_t offset = 0; offset < body.size() && !g_stop_requested; ) { //分段寫入並計算顯示資訊 8192bytes
        size_t chunk_size = min<size_t>(8192, body.size() - offset);
        ofs.write(body.data() + offset, chunk_size);
        offset += chunk_size;
        completed_bytes += static_cast<long long>(chunk_size);

        auto elapsed_sec = chrono::duration_cast<chrono::seconds>(Clock::now() - start_time).count();//下載速度，花了幾秒，預估
        double speed_bps = elapsed_sec > 0 ? static_cast<double>(completed_bytes - existing_size) / elapsed_sec : 0.0;
        string eta_text = "未知";
        if (speed_bps > 0.0 && content_length > 0) {
            long long rem_bytes = max(0LL, (existing_size + content_length) - completed_bytes);
            long long eta_sec = static_cast<long long>(rem_bytes / speed_bps);
            eta_text = to_string(eta_sec) + "s";
        }

        string pct_text = (content_length > 0)
            ? to_string(min(100LL, completed_bytes * 100 / (existing_size + content_length))) + "%"
            : "下載中";

        cout << "\r  進度: " << pct_text
             << " | 已下載: " << formatBytes(completed_bytes)
             << " | 速度: " << formatBytes(static_cast<long long>(speed_bps)) << "/s"
             << " | 剩餘: " << eta_text << "     " << flush;
        checkStopKey();
    }

    ofs.close(); //關閉檔案並更新統計
    cout << "\n  已儲存: " << out_file.string() << "\n";
    stats.downloaded_files++;
    stats.downloaded_bytes += max(0LL, completed_bytes - existing_size);
    return !g_stop_requested;
}

void crawlWebsite(const string& host,
                  const string& path,
                  const DownloadConfig& config,
                  int current_depth,
                  set<string>& visited_urls,
                  DownloadStats& stats) {
    if (g_stop_requested) {
        return;
    }

    string visit_key = host + path; //防止重複拜訪同一個網址
    if (visited_urls.count(visit_key)) {
        return;
    }
    visited_urls.insert(visit_key);

    string raw_response; //HTTP request
    if (!sendHttpGetRequest(host, path, "", raw_response)) {
        return;
    }

    size_t header_end = raw_response.find("\r\n\r\n");
    if (header_end == string::npos) {//HTTP response 的標頭和內容中間通常有 \r\n\r\n,尋找header跟body的分界
        return;
    }

    size_t first_line_end = raw_response.find("\r\n");
    string status_line = raw_response.substr(0, first_line_end);
    string body = raw_response.substr(header_end + 4);

    size_t rep_pos = 0;//修改 HTML 中部分以 / 開頭的連結
    while ((rep_pos = body.find("src=\"/", rep_pos)) != string::npos) {
        body.replace(rep_pos, 6, "src=\"");
        rep_pos += 5;
    }
    rep_pos = 0;
    while ((rep_pos = body.find("href=\"/", rep_pos)) != string::npos) {
        body.replace(rep_pos, 7, "href=\"");
        rep_pos += 6;
    }

    string local_rel_path = sanitizeLocalPath(path);
    if (status_line.find("200") == string::npos || !isExtensionAllowed(local_rel_path, config.extension_filter)) {
        return;//HTTP 狀態列是否包含 200，副檔名篩選
    }

    fs::path out_file = fs::path(config.output_dir) / local_rel_path;
    fs::create_directories(out_file.parent_path());
    ofstream ofs(out_file, ios::binary);//建立資料夾並儲存網頁
    ofs.write(body.data(), body.size());
    ofs.close();

    stats.downloaded_files++;
    stats.downloaded_bytes += static_cast<long long>(body.size());
    cout << "\n[HTML] " << out_file.string() << " (" << formatBytes(static_cast<long long>(body.size())) << ")\n";

    string lower_path = toLowerCase(path);
    bool is_html_like = (lower_path.find(".htm") != string::npos) || (!path.empty() && path.back() == '/');
    if (current_depth <= 0 || !is_html_like) {
        return;//判斷是否還要往下搜尋
    }

    regex link_regex(R"((?:src|href)\s*=\s*["']([^"']+)["'])", regex::icase);
    for (auto it = sregex_iterator(body.begin(), body.end(), link_regex);
         it != sregex_iterator() && !g_stop_requested;
         ++it) {//找出 HTML 裡的 href 和 src，DFS
        string link = (*it)[1];
        if (link.empty() || link.front() == '#' || toLowerCase(link).rfind("javascript:", 0) == 0) {
            continue;
        }

        ParsedUrl next_url;
        if (toLowerCase(link).rfind("http://", 0) == 0) {
            if (!parseHttpUrl(link, next_url)) {
                continue;
            }
        } else {
            next_url.host = host;
            if (link.front() == '/') {
                next_url.path = link;
            } else {
                size_t last_slash = path.find_last_of('/');
                string base_dir = (last_slash == string::npos) ? "/" : path.substr(0, last_slash + 1);
                next_url.path = base_dir + link;
            }
        }

        if (config.allow_external || next_url.host == host) {//遞迴呼叫
            crawlWebsite(next_url.host, next_url.path, config, current_depth - 1, visited_urls, stats);
        }
    }
}

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    cout << "========================================\n"
         << "  C++ 網站離線下載器 v1.0\n"
         << "========================================\n";

    string target_url;
    DownloadConfig config;
    int mode_choice = 1;

    if (argc >= 5) { // 命令列
        target_url = argv[1];
        config.output_dir = argv[2];
        config.max_depth = stoi(argv[3]);
        config.allow_external = (stoi(argv[4]) != 0);
        if (argc >= 6) {
            mode_choice = stoi(argv[5]);
        }
        if (argc >= 7) {
            config.extension_filter = argv[6];
        }
        if (argc >= 8) {
            config.max_size_bytes = stoll(argv[7]) * 1024;
        }
        config.resume_download = (mode_choice != 2);
    } else {
        string input_line;
        cout << "目標網址 (http://): ";
        getline(cin, target_url);

        cout << "輸出資料夾 [output]: ";
        getline(cin, config.output_dir);
        if (config.output_dir.empty()) {
            config.output_dir = "output";
        }

        cout << "遞迴下載深度 [1]: ";
        getline(cin, input_line);
        if (!input_line.empty()) {
            config.max_depth = stoi(input_line);
        }

        cout << "是否下載外部網站 (1=是, 0=否) [0]: ";
        getline(cin, input_line);
        config.allow_external = (input_line == "1");

        cout << "下載模式 (1=繼續下載, 2=重新下載) [1]: ";
        getline(cin, input_line);
        config.resume_download = (input_line != "2");

        cout << "檔案類型篩選 (例如 .html,.jpg，留空代表全部): ";
        getline(cin, config.extension_filter);

        cout << "最小檔案大小上限 KB (0=不限制): ";
        getline(cin, input_line);
        if (!input_line.empty()) {
            config.max_size_bytes = stoll(input_line) * 1024;
        }
    }

    ParsedUrl start_url;//起始網址拆成 host 和 path
    if (!parseHttpUrl(target_url, start_url)) {
        cout << "網址格式錯誤，請使用 http:// 開頭。\n";
        return 1;
    }

    WSADATA wsa_data{}; //初始化 Windows 網路功能
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        return 1;
    }

    fs::create_directories(config.output_dir);//準備下載資料並開始呼叫 crawlWebsite()
    DownloadStats stats;
    auto total_start_time = Clock::now();
    set<string> visited_urls;

    cout << "\n開始下載（按 Q 可隨時停止）...\n";
    crawlWebsite(start_url.host, start_url.path, config, config.max_depth, visited_urls, stats);
auto total_end_time = Clock::now();

long long total_seconds =
    chrono::duration_cast<chrono::seconds>(
        total_end_time - total_start_time
    ).count();
    cout << "\n========================================\n"
         << (g_stop_requested ? "已停止下載" : "下載完成") << "\n"
         << "檔案總數: " << stats.downloaded_files << "\n"
         << "總下載量: " << formatBytes(stats.downloaded_bytes) << "\n"
         << "總下載時間: " << total_seconds << " 秒\n"
         << "========================================\n";

    WSACleanup();
    return 0;
}