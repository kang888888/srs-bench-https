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

#include <stdlib.h>
#include <algorithm>

#include <string>
#include <sstream>
using namespace std;

#include <htl_core_log.hpp>
#include <htl_core_error.hpp>

#include <htl_core_uri.hpp>

/**
 * 自定义 URL 解析器，支持超长 URL（不受 uint16_t 长度限制）
 * 用于替代 http_parser_parse_url() 处理超长 query 字符串
 */
int ProtocolUrl::ParseUrlExtended(std::string http_url) {
    int ret = ERROR_SUCCESS;
    
    url = http_url;
    const char* purl = url.c_str();
    
    // 清空字段
    schema = "";
    host = "";
    port = 0;
    path = "";
    query = "";
    
    // 1. 解析 scheme (http:// 或 https://)
    size_t scheme_end = url.find("://");
    if (scheme_end != string::npos) {
        schema = url.substr(0, scheme_end);
        // 转换为小写
        std::transform(schema.begin(), schema.end(), schema.begin(), ::tolower);
    } else {
        ret = ERROR_HP_PARSE_URL;
        Error("parse url %s failed, no scheme found, ret=%d", purl, ret);
        return ret;
    }
    
    // 2. 解析 authority (host:port)
    size_t authority_start = scheme_end + 3; // 跳过 "://"
    size_t authority_end = url.find("/", authority_start);
    if (authority_end == string::npos) {
        authority_end = url.length();
    }
    
    string authority = url.substr(authority_start, authority_end - authority_start);
    
    // 处理 IPv6 地址 [::1]:8080
    size_t port_pos = string::npos;
    if (!authority.empty() && authority[0] == '[') {
        // IPv6 地址
        size_t ipv6_end = authority.find("]");
        if (ipv6_end != string::npos && ipv6_end + 1 < authority.length() && authority[ipv6_end + 1] == ':') {
            host = authority.substr(1, ipv6_end - 1); // 去掉 [ 和 ]
            port_pos = ipv6_end + 1;
        } else if (ipv6_end != string::npos) {
            host = authority.substr(1, ipv6_end - 1);
        }
    } else {
        // IPv4 地址或域名
        port_pos = authority.find(":");
        if (port_pos != string::npos) {
            host = authority.substr(0, port_pos);
        } else {
            host = authority;
        }
    }
    
    // 3. 解析端口
    if (port_pos != string::npos && port_pos + 1 < authority.length()) {
        string port_str = authority.substr(port_pos + 1);
        port = atoi(port_str.c_str());
        if (port == 0) {
            ret = ERROR_HP_PARSE_URL;
            Error("parse url %s failed, invalid port, ret=%d", purl, ret);
            return ret;
        }
    } else {
        // 默认端口
        if (schema == "https") {
            port = 443;
        } else {
            port = 80;
        }
    }
    
    // 4. 解析 path 和 query
    if (authority_end < url.length()) {
        size_t path_start = authority_end;
        size_t query_pos = url.find("?", path_start);
        
        if (query_pos != string::npos) {
            path = url.substr(path_start, query_pos - path_start);
            query = url.substr(query_pos + 1); // query 字符串，无长度限制
        } else {
            path = url.substr(path_start);
        }
    } else {
        path = "/";
    }
    
    // 如果 path 为空，设置为 "/"
    if (path.empty()) {
        path = "/";
    }
    
    Verbose("parse url success: scheme=%s, host=%s, port=%d, path=%s, query_len=%zu", 
        schema.c_str(), host.c_str(), port, path.c_str(), query.length());
    
    return ret;
}

Uri::Uri(){
}

Uri::~Uri(){
}

ProtocolUrl::ProtocolUrl(){
}

ProtocolUrl::~ProtocolUrl(){
}

int ProtocolUrl::Initialize(std::string http_url){
    int ret = ERROR_SUCCESS;
    
    url = http_url;
    const char* purl = url.c_str();

    // 首先尝试使用 http_parser_parse_url 解析
    if((ret = http_parser_parse_url(purl, url.length(), 0, &hp_u)) != 0){
        // 如果解析失败（可能是 URL 太长），使用扩展解析器
        Warn("http_parser_parse_url failed, try extended parser. code=%d", ret);
        
        if((ret = ParseUrlExtended(http_url)) != ERROR_SUCCESS){
            Error("parse url %s failed with extended parser, ret=%d", purl, ret);
            return ret;
        }
        
        // 扩展解析器已设置所有字段，直接返回
        return ret;
    }
    
    // 使用 http_parser 解析成功，提取字段
    if(Get(UF_SCHEMA) != ""){
        schema = Get(UF_SCHEMA);
        // 转换为小写
        std::transform(schema.begin(), schema.end(), schema.begin(), ::tolower);
    }
    
    host = Get(UF_HOST);
    
    if(Get(UF_PORT) != ""){
        port = atoi(Get(UF_PORT).c_str());
    } else {
        // 如果 URL 中没有显式指定端口，根据 schema 设置默认端口
        if (schema == "https") {
            port = 443;
        } else {
            port = 80;  // HTTP 默认端口
        }
    }
    
    path = Get(UF_PATH);
    
    if (Get(UF_QUERY) != "") {
        query = Get(UF_QUERY);
    }
    
    return ret;
}

const char* ProtocolUrl::GetUrl(){
    return url.c_str();
}

const char* ProtocolUrl::GetSchema(){
    return schema.c_str();
}

const char* ProtocolUrl::GetHost(){
    return host.c_str();
}

int ProtocolUrl::GetPort(){
    return port;
}

string ProtocolUrl::Get(http_parser_url_fields field){
    return HttpUrl::GetUriField(url, &hp_u, field);
}

string ProtocolUrl::GetUriField(string uri, http_parser_url* hp_u, http_parser_url_fields field){
    if((hp_u->field_set & (1 << field)) == 0){
        return "";
    }
    
    // 检查字段长度是否超过 uint16_t 限制
    // 如果超过，说明使用了扩展解析器，直接返回已解析的字段
    if(field == UF_QUERY && hp_u->field_data[field].len == 65535){
        // 可能是截断的，使用扩展解析器的结果
        return "";
    }
    
    Verbose("uri field matched, off=%d, len=%d, value=%.*s", 
        hp_u->field_data[field].off, hp_u->field_data[field].len, hp_u->field_data[field].len, 
        uri.c_str() + hp_u->field_data[field].off);
        
    return uri.substr(hp_u->field_data[field].off, hp_u->field_data[field].len);
}

HttpUrl::HttpUrl(){
    port = 80;
}

HttpUrl::~HttpUrl(){
}

#define PROTOCOL_HTTP "http://"
#define PROTOCOL_HTTPS "https://"
string HttpUrl::Resolve(string origin_url){
    string copy = origin_url;
    
    size_t pos = string::npos;
    string key = "./";
    if((pos = origin_url.find(key)) == 0){
        copy = origin_url.substr(key.length());
    }
    
    // uri
    if(copy.find(PROTOCOL_HTTP) == 0 || copy.find(PROTOCOL_HTTPS) == 0){
        return copy;
    }
    
    // abs or relative url
    stringstream ss;
    ss << schema << "://" << host;
        
    if(port != 80){
        ss << ":" << port;
    }
    
    // relative path
    if(copy.find("/") != 0){
        string dir = path;
        
        if((pos = dir.rfind("/")) != string::npos){
            dir = dir.substr(0, pos);
        }
        
        ss << dir << "/";
    }
        
    ss << copy;
    
    return ss.str();
}

HttpUrl* HttpUrl::Copy(){
    HttpUrl* copy = new HttpUrl();
    
    copy->Initialize(url);
    
    return copy;
}

const char* HttpUrl::GetPath(){
    path_query = path;
    if (!query.empty()) {
        path_query += "?" + query;
    }
    return path_query.c_str();
}

RtmpUrl::RtmpUrl(){
    port = 1935;
}

RtmpUrl::~RtmpUrl(){
}

int RtmpUrl::Initialize(std::string http_url){
    int ret = ERROR_SUCCESS;
    
    if((ret = ProtocolUrl::Initialize(http_url)) != ERROR_SUCCESS){
        return ret;
    }
    
    // TODO: support rewrite vhost in query.
    vhost = host;

    app = path.c_str() + 1;
    
    size_t pos = string::npos;
    if((pos = app.find("/")) == string::npos){
        ret = ERROR_RTMP_URL;
        Error("invalid rtmp url, no stream found, ret=%d", ret);
        return ret;
    }
    
    stream = app.substr(pos + 1);
    app = app.substr(0, pos);
    if (!query.empty()) {
        stream += "?" + query;
    }
    
    stringstream ss;
    ss << schema << "://" << vhost << ":" << port << "/" << app;
    tcUrl = ss.str();
    
    return ret;
}

const char* RtmpUrl::GetTcUrl(){
    return tcUrl.c_str();
}

const char* RtmpUrl::GetVhost(){
    return vhost.c_str();
}

const char* RtmpUrl::GetApp(){
    return app.c_str();
}

const char* RtmpUrl::GetStream(){
    return stream.c_str();
}

