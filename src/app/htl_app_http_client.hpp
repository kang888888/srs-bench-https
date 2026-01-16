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

#ifndef _htl_app_http_client_hpp
#define _htl_app_http_client_hpp

/*
#include <htl_app_http_client.hpp>
*/
#include <string>

#include <htl_core_uri.hpp>
#include <htl_os_st.hpp>
#ifdef WITH_OPENSSL
#include <htl_os_st_ssl.hpp>
#endif

#include <sys/uio.h>  // for iovec
#include <unistd.h>    // for ssize_t

// Base socket interface for unified access
class ISocket
{
public:
    virtual ~ISocket() {}
    virtual SocketStatus Status() = 0;
    virtual int Connect(const char* ip, int port, const char* hostname = NULL) = 0;
    virtual int Read(const void* buf, size_t size, ssize_t* nread) = 0;
    virtual int Readv(const struct iovec *iov, int iov_size, ssize_t* nread) = 0;
    virtual int ReadFully(const void* buf, size_t size, ssize_t* nread) = 0;
    virtual int Write(const void* buf, size_t size, ssize_t* nwrite) = 0;
    virtual int Writev(const struct iovec *iov, int iov_size, ssize_t* nwrite) = 0;
    virtual int Close() = 0;
};

// Wrapper for StSocket to implement ISocket
class StSocketWrapper : public ISocket
{
private:
    StSocket* socket;
public:
    StSocketWrapper() : socket(new StSocket()) {}
    virtual ~StSocketWrapper() { delete socket; }
    virtual SocketStatus Status() { return socket->Status(); }
    virtual int Connect(const char* ip, int port, const char* hostname = NULL) { (void)hostname; return socket->Connect(ip, port); }
    virtual int Read(const void* buf, size_t size, ssize_t* nread) { return socket->Read(buf, size, nread); }
    virtual int Readv(const iovec *iov, int iov_size, ssize_t* nread) { return socket->Readv(iov, iov_size, nread); }
    virtual int ReadFully(const void* buf, size_t size, ssize_t* nread) { return socket->ReadFully(buf, size, nread); }
    virtual int Write(const void* buf, size_t size, ssize_t* nwrite) { return socket->Write(buf, size, nwrite); }
    virtual int Writev(const iovec *iov, int iov_size, ssize_t* nwrite) { return socket->Writev(iov, iov_size, nwrite); }
    virtual int Close() { return socket->Close(); }
};

#ifdef WITH_OPENSSL
// Wrapper for StSslSocket to implement ISocket
class StSslSocketWrapper : public ISocket
{
private:
    StSslSocket* socket;
public:
    StSslSocketWrapper() : socket(new StSslSocket()) {}
    virtual ~StSslSocketWrapper() { delete socket; }
    virtual SocketStatus Status() { return socket->Status(); }
    virtual int Connect(const char* ip, int port, const char* hostname = NULL) { return socket->Connect(ip, port, hostname); }
    virtual int Read(const void* buf, size_t size, ssize_t* nread) { return socket->Read(buf, size, nread); }
    virtual int Readv(const iovec *iov, int iov_size, ssize_t* nread) { return socket->Readv(iov, iov_size, nread); }
    virtual int ReadFully(const void* buf, size_t size, ssize_t* nread) { return socket->ReadFully(buf, size, nread); }
    virtual int Write(const void* buf, size_t size, ssize_t* nwrite) { return socket->Write(buf, size, nwrite); }
    virtual int Writev(const iovec *iov, int iov_size, ssize_t* nwrite) { return socket->Writev(iov, iov_size, nwrite); }
    virtual int Close() { return socket->Close(); }
};
#endif

class StHttpClient
{
private:
    std::string connected_ip;
    HttpUrl* connected_url;
    ISocket* socket;
private:
    http_parser http_header;
public:
    StHttpClient();
    virtual ~StHttpClient();
public:
    /**
    * download the content specified by url using HTTP GET method.
    * @response the string pointer which store the content. ignore content if set to NULL.
    */
    virtual int DownloadString(HttpUrl* url, std::string* response);
public:
    /**
    * when get response and parse header completed, return the header.
    * if not parsed, header set to zero.
    */
    virtual http_parser* GetResponseHeader();
private:
    static int on_headers_complete(http_parser* parser);
    virtual void OnHeaderCompleted(http_parser* parser);
private:
    virtual int ParseResponse(HttpUrl* url, string* response);
    virtual int ParseResponseBody(HttpUrl* url, string* response, int body_received);
    virtual int ParseResponseBodyData(HttpUrl* url, string* response, uint64_t body_left, const void* buf, size_t size, bool is_chunked);
    virtual int ParseResponseHeader(string* response, int& body_received);
    virtual int Connect(HttpUrl* url);
    virtual int CheckUrl(HttpUrl* url);
};

#endif
