/*
The MIT License (MIT)

Copyright (c) 2013-2015 winlin

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
the Software, and to permit persons to whom the Software is furnished to do so,
subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
*/

#include <htl_stdinc.hpp>

#include <inttypes.h>
#include <assert.h>
#include <algorithm>

#include <string>
#include <sstream>
using namespace std;

#include <htl_core_error.hpp>
#include <htl_core_log.hpp>

#include <htl_app_http_client.hpp>

StHttpClient::StHttpClient(){
    socket = NULL;
    connected_url = NULL;
}

StHttpClient::~StHttpClient(){
    if(socket){
        socket->Close();
        delete socket;
        socket = NULL;
    }

    delete connected_url;
    connected_url = NULL;
}

int StHttpClient::DownloadString(HttpUrl* url, std::string* response){
    int ret = ERROR_SUCCESS;
    
    if((ret = CheckUrl(url)) != ERROR_SUCCESS){
        Error("[HTTP] check url failed. url=%s, ret=%d", url->GetUrl(), ret);
        return ret;
    }
    
    if((ret = Connect(url)) != ERROR_SUCCESS){
        Error("[HTTP] connect failed. url=%s, ret=%d", url->GetUrl(), ret);
        return ret;
    }

    // send GET request to read content
    // GET %s HTTP/1.1\r\nHost: %s\r\n\r\n
    stringstream ss;
    ss << "GET " << url->GetPath() << " "
        << "HTTP/1.1\r\n"
        << "Host: " << url->GetHost() << "\r\n"
        << "Connection: Keep-Alive" << "\r\n"
        << "User-Agent: " << ProductHTTPName << "\r\n"
        << "\r\n";
    
    string request = ss.str();
    
    ssize_t nwrite;
    if((ret = socket->Write(request.c_str(), request.length(), &nwrite)) != ERROR_SUCCESS){
        Error("[HTTP] write request failed. ret=%d, nwrite=%zd", ret, nwrite);
        return ret;
    }
    
    if((ret = ParseResponse(url, response)) != ERROR_SUCCESS){
        Error("[HTTP] parse response failed. url=%s, ret=%d", url->GetUrl(), ret);
        return ret;
    }
    
    return ret;
}

http_parser* StHttpClient::GetResponseHeader(){
    return &http_header;
}

int StHttpClient::on_headers_complete(http_parser* parser){
    StHttpClient* obj = (StHttpClient*)parser->data;
    obj->OnHeaderCompleted(parser);
    
    // see http_parser.c:1570, return 1 to skip body.
    return 1;
}

void StHttpClient::OnHeaderCompleted(http_parser* parser){
    // save the parser status when header parse completed.
    memcpy(&http_header, parser, sizeof(http_header));
}

int StHttpClient::ParseResponse(HttpUrl* url, string* response){
    int ret = ERROR_SUCCESS;

    int body_received = 0;
    if((ret = ParseResponseHeader(response, body_received)) != ERROR_SUCCESS){
        Error("[HTTP] parse response header failed. url=%s, ret=%d", url->GetUrl(), ret);
        return ret;
    }

    // Check HTTP status code - only 2xx status codes are considered successful
    if(http_header.status_code < 200 || http_header.status_code >= 300){
        ret = ERROR_HTTP_RESPONSE;
        Error("[HTTP] HTTP error status: %d for url=%s", http_header.status_code, url->GetUrl());
        // Still try to read the error response body for debugging
        int body_ret = ParseResponseBody(url, response, body_received);
        if(body_ret != ERROR_SUCCESS){
            Warn("[HTTP] failed to read error response body. ret=%d", body_ret);
        }
        // For 403 Forbidden, return immediately without retrying
        if(http_header.status_code == 403){
            Error("[HTTP] HTTP 403 Forbidden - stopping task immediately");
        }
        return ret;
    }

    if((ret = ParseResponseBody(url, response, body_received)) != ERROR_SUCCESS){
        Error("[HTTP] parse response body failed. url=%s, ret=%d", url->GetUrl(), ret);
        return ret;
    }
    
    return ret;
}

int StHttpClient::ParseResponseBody(HttpUrl* url, string* response, int body_received){
    int ret = ERROR_SUCCESS;
    
    assert(url != NULL);
    
    // 处理 chunked 传输（content_length=-1）或流式传输
    // 如果 content_length 为 -1，表示服务器使用 chunked 传输或没有指定长度
    // 这种情况下需要持续读取直到连接关闭
    bool is_chunked = (http_header.content_length == (uint64_t)-1 || http_header.content_length == 0);
    
    uint64_t body_left = is_chunked ? (uint64_t)-1 : (http_header.content_length - body_received);
    
    if(response != NULL){
        char buf[HTTP_BODY_BUFFER];
        return ParseResponseBodyData(url, response, body_left, (const void*)buf, (size_t)HTTP_BODY_BUFFER, is_chunked);
    }
    else{
        // if ignore response, use shared fast memory.
        static char buf[HTTP_BODY_BUFFER];
        return ParseResponseBodyData(url, response, body_left, (const void*)buf, (size_t)HTTP_BODY_BUFFER, is_chunked);
    }
    
    return ret;
}

int StHttpClient::ParseResponseBodyData(HttpUrl* url, string* response, uint64_t body_left, const void* buf, size_t size, bool is_chunked){
    int ret = ERROR_SUCCESS;
    
    assert(url != NULL);
    
    uint64_t total_received = is_chunked ? 0 : (http_header.content_length - body_left);
    int read_count = 0;
    int64_t start_time = StUtility::GetCurrentTime();
    int64_t last_report_time = start_time;
    uint64_t last_report_bytes = total_received;
    
    // 对于 chunked 传输，持续读取直到连接关闭（nread=0）
    // 对于固定长度传输，读取指定长度
    while(is_chunked || body_left > 0){
        read_count++;
        size_t read_size = is_chunked ? size : ((size < body_left) ? size : (size_t)body_left);
        
        ssize_t nread;
        if((ret = socket->Read(buf, read_size, &nread)) != ERROR_SUCCESS){
            // 对于 chunked 传输，读取失败可能表示流结束
            if(is_chunked && ret == ERROR_READ && nread == 0){
                break;
            }
            Error("[HTTP] read body failed. ret=%d, nread=%zd, remaining=%"PRIu64", read_count=%d, is_chunked=%d", 
                ret, nread, body_left, read_count, is_chunked);
            return ret;
        }
        
        if(nread > 0){
            if(response != NULL){
                response->append((char*)buf, nread);
            }
            
            total_received += nread;
            if(!is_chunked){
                body_left -= nread;
            }
            
            // 更新统计信息
            int64_t current_time = StUtility::GetCurrentTime();
            int64_t time_since_last_report = current_time - last_report_time;
            
            if(read_count % 10 == 0 || (ssize_t)nread >= (ssize_t)size || (!is_chunked && body_left == 0)){
                // 计算速度：使用自上次报告以来的时间和数据量
                uint64_t bytes_since_last_report = total_received - last_report_bytes;
                
                last_report_time = current_time;
                last_report_bytes = total_received;
            }
        } else {
            // nread == 0 表示连接关闭
            if(!is_chunked){
                Warn("[HTTP] read returned 0 bytes, remaining=%"PRIu64, body_left);
            }
            break;
        }
    }
    
    return ret;
}

int StHttpClient::ParseResponseHeader(string* response, int& body_received){
    int ret = ERROR_SUCCESS;

    http_parser_settings settings;
    
    memset(&settings, 0, sizeof(settings));
    settings.on_headers_complete = on_headers_complete;
    
    http_parser parser;
    http_parser_init(&parser, HTTP_RESPONSE);
    // callback object ptr.
    parser.data = (void*)this;
    
    // reset response header.
    memset(&http_header, 0, sizeof(http_header));
    
    // parser header.
    char buf[HTTP_HEADER_BUFFER];
    int header_read_count = 0;
    for(;;){
        ssize_t nread;
        if((ret = socket->Read((const void*)buf, (size_t)sizeof(buf), &nread)) != ERROR_SUCCESS){
            Error("[HTTP] read response header failed. ret=%d, nread=%zd", ret, nread);
            return ret;
        }
        
        header_read_count++;
        
        ssize_t nparsed = http_parser_execute(&parser, &settings, buf, nread);

        // check header size.
        if(http_header.nread != 0){
            body_received = nread - nparsed;
                
            if(response != NULL && body_received > 0){
                response->append(buf + nparsed, body_received);
            }

            return ret;
        }
        
        if(nparsed != nread){
            ret = ERROR_HP_PARSE_RESPONSE;
            Error("[HTTP] parse response header error: parsed(%zd)!=read(%zd), ret=%d", nparsed, nread, ret);
            return ret;
        }
    }
    
    return ret;
}

int StHttpClient::Connect(HttpUrl* url){
    int ret = ERROR_SUCCESS;
    
    // Get schema and normalize to lowercase
    string schema = url->GetSchema();
    std::transform(schema.begin(), schema.end(), schema.begin(), ::tolower);
    
    // Check if we need to create a new socket or reuse existing
    bool need_new_socket = false;
    if(socket == NULL){
        need_new_socket = true;
    } else if(socket->Status() != SocketConnected){
        // Socket exists but not connected, close and recreate
        socket->Close();
        delete socket;
        socket = NULL;
        need_new_socket = true;
    } else {
        // Socket already connected, check if we can reuse
        return ret;
    }
    
    // Create appropriate socket based on scheme
    if(need_new_socket){
        if(schema == "https"){
#ifdef WITH_OPENSSL
            socket = new StSslSocketWrapper();
#else
            ret = ERROR_NOT_SUPPORT;
            Error("[HTTP] HTTPS not supported, OpenSSL not available. Please use HTTP URL or compile with OpenSSL support.");
            return ret;
#endif
        } else {
            socket = new StSocketWrapper();
        }
    }
    
    string ip;
    if((ret = StUtility::DnsResolve(url->GetHost(), ip)) != ERROR_SUCCESS){
        Error("[HTTP] dns resolve failed. host=%s, ret=%d", url->GetHost(), ret);
        return ret;
    }
    
    // For HTTPS, pass hostname for SNI
    const char* hostname = (schema == "https") ? url->GetHost() : NULL;
    if((ret = socket->Connect(ip.c_str(), url->GetPort(), hostname)) != ERROR_SUCCESS){
        Error("[HTTP] connect failed. ip=%s, port=%d, schema=%s, ret=%d", 
            ip.c_str(), url->GetPort(), schema.c_str(), ret);
        return ret;
    }
    
    return ret;
}

int StHttpClient::CheckUrl(HttpUrl* url){
    int ret = ERROR_SUCCESS;
    
    if(connected_url == NULL){
        connected_url = url->Copy();
        // 初始化时记录 host 和 port，不记录 IP（CDN 可能返回不同 IP）
        return ret;
    }
    
    // 只检查 host 和 port，不检查 IP 地址
    // 原因：CDN/负载均衡场景下，同一域名可能解析到不同的 IP 地址，这是正常行为
    if(connected_url->GetHost() != string(url->GetHost()) || connected_url->GetPort() != url->GetPort()){
        ret = ERROR_HP_EP_CHNAGED;
        Error("invalid url=%s, endpoint change from %s:%d to %s:%d", 
            url->GetUrl(), connected_url->GetHost(), connected_url->GetPort(), 
            url->GetHost(), url->GetPort());
            
        return ret;
    }
    
    return ret;
}

