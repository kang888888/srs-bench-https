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

#ifndef _htl_os_st_ssl_hpp
#define _htl_os_st_ssl_hpp

/*
#include <htl_os_st_ssl.hpp>
*/

#include <htl_os_st.hpp>

#ifdef WITH_OPENSSL
#include <openssl/ssl.h>
#include <openssl/err.h>

// SSL Socket based on st, wraps OpenSSL
class StSslSocket
{
private:
    StSocket* base_socket;
    SSL_CTX* ssl_ctx;
    SSL* ssl;
    SocketStatus status;
    bool ssl_initialized;
private:
    static bool ssl_library_initialized;
    static SSL_CTX* shared_ssl_ctx;
    static int InitializeSslLibrary();
    static SSL_CTX* GetSharedSslContext();
public:
    StSslSocket();
    virtual ~StSslSocket();
public:
    virtual st_netfd_t GetStfd();
    virtual SocketStatus Status();
    virtual int Connect(const char* ip, int port, const char* hostname = NULL);
    virtual int Read(const void* buf, size_t size, ssize_t* nread);
    virtual int Readv(const iovec *iov, int iov_size, ssize_t* nread);
    virtual int ReadFully(const void* buf, size_t size, ssize_t* nread);
    virtual int Write(const void* buf, size_t size, ssize_t* nwrite);
    virtual int Writev(const iovec *iov, int iov_size, ssize_t* nwrite);
    virtual int Close();
};

#endif // WITH_OPENSSL

#endif
