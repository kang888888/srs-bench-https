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

#ifdef WITH_OPENSSL

#include <htl_stdinc.hpp>

#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <cstring>
#include <fcntl.h>
#include <poll.h>

#include <htl_core_error.hpp>
#include <htl_core_log.hpp>
#include <htl_os_st.hpp>

#include <htl_os_st_ssl.hpp>

bool StSslSocket::ssl_library_initialized = false;
SSL_CTX* StSslSocket::shared_ssl_ctx = NULL;

int StSslSocket::InitializeSslLibrary(){
    // In state-threads, static initialization is safe because only one coroutine
    // can execute at a time (cooperative multitasking)
    if(ssl_library_initialized){
        return ERROR_SUCCESS;
    }
    
    // Initialize OpenSSL
    // Note: OpenSSL 1.1.0+ doesn't require explicit initialization, but we do it for compatibility
    #if OPENSSL_VERSION_NUMBER < 0x10100000L
    SSL_library_init();
    SSL_load_error_strings();
    OpenSSL_add_all_algorithms();
    #else
    // OpenSSL 1.1.0+ initializes automatically
    #endif
    
    ssl_library_initialized = true;
    
    return ERROR_SUCCESS;
}

SSL_CTX* StSslSocket::GetSharedSslContext(){
    // In state-threads, static variable access is safe because only one coroutine
    // can execute at a time (cooperative multitasking), so no locking needed
    if(shared_ssl_ctx != NULL){
        return shared_ssl_ctx;
    }
    
    // Initialize SSL library first
    InitializeSslLibrary();
    
    // Create shared SSL context
    // In state-threads, this is safe because only one coroutine executes at a time
    #if OPENSSL_VERSION_NUMBER >= 0x10100000L
    shared_ssl_ctx = SSL_CTX_new(TLS_client_method());
    #else
    shared_ssl_ctx = SSL_CTX_new(SSLv23_client_method());
    #endif
    
    if(shared_ssl_ctx == NULL){
        char err_buf[256];
        ERR_error_string_n(ERR_get_error(), err_buf, sizeof(err_buf));
        Error("[SSL] SSL_CTX_new failed for shared context: %s", err_buf);
        return NULL;
    }
    
    // For testing, skip certificate verification
    // In production, should verify certificates
    SSL_CTX_set_verify(shared_ssl_ctx, SSL_VERIFY_NONE, NULL);
    
    // Don't set SSL_MODE_AUTO_RETRY - we manually handle WANT_READ/WRITE
    // using st_netfd_poll for proper state-threads integration
    
    return shared_ssl_ctx;
}

StSslSocket::StSslSocket(){
    base_socket = new StSocket();
    ssl_ctx = NULL;
    ssl = NULL;
    status = SocketInit;
    ssl_initialized = false;
}

StSslSocket::~StSslSocket(){
    Close();
    
    if(base_socket){
        delete base_socket;
        base_socket = NULL;
    }
}

st_netfd_t StSslSocket::GetStfd(){
    if(base_socket){
        return base_socket->GetStfd();
    }
    return NULL;
}

SocketStatus StSslSocket::Status(){
    return status;
}

int StSslSocket::Connect(const char* ip, int port, const char* hostname){
    int ret = ERROR_SUCCESS;
    
    // Initialize SSL library
    if((ret = InitializeSslLibrary()) != ERROR_SUCCESS){
        Error("[SSL] initialize SSL library failed. ret=%d", ret);
        return ret;
    }
    
    // First, connect using base socket
    // Add retry logic for connection failures
    int connect_retries = 0;
    int max_connect_retries = 3;
    bool connected = false;
    
    while(connect_retries < max_connect_retries && !connected){
        if((ret = base_socket->Connect(ip, port)) == ERROR_SUCCESS){
            connected = true;
            break;
        }
        
        connect_retries++;
        if(connect_retries < max_connect_retries){
            int backoff_ms = (1 << connect_retries) * 100; // Exponential backoff
            Warn("[SSL] base socket connect failed (attempt %d/%d), retrying after %dms...", 
                connect_retries, max_connect_retries, backoff_ms);
            st_usleep(backoff_ms * 1000);
        }
    }
    
    if(!connected){
        Error("[SSL] base socket connect failed after %d retries. ret=%d", max_connect_retries, ret);
        return ret;
    }
    
    // Use shared SSL context for better performance and thread safety
    ssl_ctx = GetSharedSslContext();
    if(ssl_ctx == NULL){
        ret = ERROR_SOCKET;
        Error("[SSL] get shared SSL context failed");
        return ret;
    }
    
    // Create SSL object from shared context
    ssl = SSL_new(ssl_ctx);
    if(ssl == NULL){
        ret = ERROR_SOCKET;
        Error("[SSL] SSL_new failed");
        // Don't free shared_ssl_ctx, it's shared
        return ret;
    }
    
    // Set the socket file descriptor
    int fd = st_netfd_fileno(base_socket->GetStfd());
    
    // In state-threads, sockets are non-blocking by default (managed by st library)
    // OpenSSL needs to know the socket is non-blocking to return SSL_ERROR_WANT_READ/WRITE
    // We don't change the socket flags - state-threads manages them
    
    if(SSL_set_fd(ssl, fd) != 1){
        ret = ERROR_SOCKET;
        Error("[SSL] SSL_set_fd failed");
        SSL_free(ssl);
        ssl = NULL;
        // Don't free shared_ssl_ctx, it's shared
        return ret;
    }
    
    // Don't set SSL_MODE_AUTO_RETRY - we need to manually handle WANT_READ/WRITE
    // using st_netfd_poll for proper state-threads integration
    
    // Set SNI (Server Name Indication) if hostname provided
    if(hostname != NULL && strlen(hostname) > 0){
        SSL_set_tlsext_host_name(ssl, hostname);
    }
    
    // Perform SSL handshake
    // SSL_connect may return SSL_ERROR_WANT_READ or SSL_ERROR_WANT_WRITE
    // In state-threads, we need to wait for I/O readiness using st_read/st_write
    st_netfd_t stfd = base_socket->GetStfd();
    if(stfd == NULL){
        ret = ERROR_SOCKET;
        Error("[SSL] base socket stfd is NULL");
        SSL_free(ssl);
        ssl = NULL;
        // Don't free shared_ssl_ctx, it's shared
        return ret;
    }
    
    int ssl_ret;
    int max_retries = 100; // Maximum retries for SSL handshake (increased for better reliability)
    int retry_count = 0;
    st_utime_t handshake_timeout = 30 * 1000 * 1000; // 30 seconds timeout for handshake
    
    while(retry_count < max_retries){
        ssl_ret = SSL_connect(ssl);
        
        if(ssl_ret == 1){
            // Handshake successful
            break;
        }
        
        int ssl_err = SSL_get_error(ssl, ssl_ret);
        
        if(ssl_err == SSL_ERROR_WANT_READ){
            // Need to wait for socket to be readable
            // In state-threads, use st_netfd_poll to wait for socket readiness
            if(st_netfd_poll(stfd, POLLIN, handshake_timeout) < 0){
                ret = ERROR_CONNECT;
                Error("[SSL] st_netfd_poll(POLLIN) failed during SSL handshake. errno=%d(%s)", 
                    errno, strerror(errno));
                SSL_free(ssl);
                ssl = NULL;
                base_socket->Close();
                return ret;
            }
            retry_count++;
            continue;
        } else if(ssl_err == SSL_ERROR_WANT_WRITE){
            // Need to wait for socket to be writable
            // In state-threads, use st_netfd_poll to wait for socket readiness
            if(st_netfd_poll(stfd, POLLOUT, handshake_timeout) < 0){
                ret = ERROR_CONNECT;
                Error("[SSL] st_netfd_poll(POLLOUT) failed during SSL handshake. errno=%d(%s)", 
                    errno, strerror(errno));
                SSL_free(ssl);
                ssl = NULL;
                base_socket->Close();
                return ret;
            }
            retry_count++;
            continue;
        } else {
            // Real error
            char err_buf[256];
            ERR_error_string_n(ERR_get_error(), err_buf, sizeof(err_buf));
            
            ret = ERROR_CONNECT;
            Error("[SSL] SSL_connect failed. ret=%d, ssl_err=%d, error=%s", 
                ssl_ret, ssl_err, err_buf);
            
            // Clean up
            SSL_free(ssl);
            ssl = NULL;
            // Don't free shared_ssl_ctx, it's shared
            base_socket->Close();
            
            return ret;
        }
    }
    
    if(ssl_ret != 1){
        ret = ERROR_CONNECT;
        Error("[SSL] SSL_connect failed after %d retries", retry_count);
        SSL_free(ssl);
        ssl = NULL;
        // Don't free shared_ssl_ctx, it's shared
        base_socket->Close();
        return ret;
    }
    
    ssl_initialized = true;
    status = SocketConnected;
    
    return ret;
}

int StSslSocket::Read(const void* buf, size_t size, ssize_t* nread){
    int ret = ERROR_SUCCESS;
    
    if(!ssl_initialized || ssl == NULL){
        ret = ERROR_READ;
        Error("[SSL] SSL not initialized");
        return ret;
    }
    
    st_netfd_t stfd = base_socket->GetStfd();
    if(stfd == NULL){
        ret = ERROR_READ;
        Error("[SSL] base socket stfd is NULL");
        return ret;
    }
    
    st_utime_t read_timeout = ST_UTIME_NO_TIMEOUT;
    int max_retries = 100;
    int retry_count = 0;
    int got = 0;
    
    while(retry_count < max_retries){
        got = SSL_read(ssl, (void*)buf, size);
        
        if(got > 0){
            // Success
            break;
        }
        
        int ssl_err = SSL_get_error(ssl, got);
        
        if(ssl_err == SSL_ERROR_WANT_READ){
            // Need to wait for socket to be readable
            if(st_netfd_poll(stfd, POLLIN, read_timeout) < 0){
                ret = ERROR_READ;
                Error("[SSL] st_netfd_poll(POLLIN) failed during SSL_read. errno=%d(%s)", 
                    errno, strerror(errno));
                status = SocketDisconnected;
                return ret;
            }
            retry_count++;
            continue;
        } else if(ssl_err == SSL_ERROR_WANT_WRITE){
            // Need to wait for socket to be writable
            if(st_netfd_poll(stfd, POLLOUT, read_timeout) < 0){
                ret = ERROR_READ;
                Error("[SSL] st_netfd_poll(POLLOUT) failed during SSL_read. errno=%d(%s)", 
                    errno, strerror(errno));
                status = SocketDisconnected;
                return ret;
            }
            retry_count++;
            continue;
        } else if(ssl_err == SSL_ERROR_ZERO_RETURN){
            // Connection closed gracefully
            errno = ECONNRESET;
            ret = ERROR_READ;
            status = SocketDisconnected;
            break;
        } else {
            // Real error
            ret = ERROR_READ;
            char err_buf[256];
            ERR_error_string_n(ERR_get_error(), err_buf, sizeof(err_buf));
            Error("[SSL] SSL_read failed. got=%d, ssl_err=%d, error=%s", got, ssl_err, err_buf);
            status = SocketDisconnected;
            break;
        }
    }
    
    if(got <= 0 && retry_count >= max_retries){
        ret = ERROR_READ;
        Error("[SSL] SSL_read failed after %d retries", retry_count);
        status = SocketDisconnected;
    }
    
    if(got > 0 && statistic){
        statistic->OnRead(context->GetId(), got);
    }
    
    if(nread){
        *nread = got;
    }
    
    return ret;
}

int StSslSocket::Readv(const iovec *iov, int iov_size, ssize_t* nread){
    // SSL doesn't support readv directly, read into first buffer
    if(iov_size > 0 && iov[0].iov_len > 0){
        return Read(iov[0].iov_base, iov[0].iov_len, nread);
    }
    return ERROR_READ;
}

int StSslSocket::ReadFully(const void* buf, size_t size, ssize_t* nread){
    int ret = ERROR_SUCCESS;
    size_t total_read = 0;
    ssize_t nread_partial = 0;
    
    while(total_read < size){
        if((ret = Read((char*)buf + total_read, size - total_read, &nread_partial)) != ERROR_SUCCESS){
            break;
        }
        
        if(nread_partial <= 0){
            ret = ERROR_READ;
            break;
        }
        
        total_read += nread_partial;
    }
    
    if(nread){
        *nread = total_read;
    }
    
    if(total_read != size){
        ret = ERROR_READ;
    }
    
    return ret;
}

int StSslSocket::Write(const void* buf, size_t size, ssize_t* nwrite){
    int ret = ERROR_SUCCESS;
    
    if(!ssl_initialized || ssl == NULL){
        ret = ERROR_SEND;
        Error("[SSL] SSL not initialized");
        return ret;
    }
    
    st_netfd_t stfd = base_socket->GetStfd();
    if(stfd == NULL){
        ret = ERROR_SEND;
        Error("[SSL] base socket stfd is NULL");
        return ret;
    }
    
    st_utime_t write_timeout = ST_UTIME_NO_TIMEOUT;
    int max_retries = 100;
    int retry_count = 0;
    int written = 0;
    
    while(retry_count < max_retries){
        written = SSL_write(ssl, buf, size);
        
        if(written > 0){
            // Success
            break;
        }
        
        int ssl_err = SSL_get_error(ssl, written);
        
        if(ssl_err == SSL_ERROR_WANT_READ){
            // Need to wait for socket to be readable
            if(st_netfd_poll(stfd, POLLIN, write_timeout) < 0){
                ret = ERROR_SEND;
                Error("[SSL] st_netfd_poll(POLLIN) failed during SSL_write. errno=%d(%s)", 
                    errno, strerror(errno));
                status = SocketDisconnected;
                return ret;
            }
            retry_count++;
            continue;
        } else if(ssl_err == SSL_ERROR_WANT_WRITE){
            // Need to wait for socket to be writable
            if(st_netfd_poll(stfd, POLLOUT, write_timeout) < 0){
                ret = ERROR_SEND;
                Error("[SSL] st_netfd_poll(POLLOUT) failed during SSL_write. errno=%d(%s)", 
                    errno, strerror(errno));
                status = SocketDisconnected;
                return ret;
            }
            retry_count++;
            continue;
        } else {
            // Real error
            ret = ERROR_SEND;
            char err_buf[256];
            ERR_error_string_n(ERR_get_error(), err_buf, sizeof(err_buf));
            Error("[SSL] SSL_write failed. written=%d, ssl_err=%d, error=%s", written, ssl_err, err_buf);
            status = SocketDisconnected;
            break;
        }
    }
    
    if(written <= 0 && retry_count >= max_retries){
        ret = ERROR_SEND;
        Error("[SSL] SSL_write failed after %d retries", retry_count);
        status = SocketDisconnected;
    }
    
    if(written > 0 && statistic){
        statistic->OnWrite(context->GetId(), written);
    }
    
    if(nwrite){
        *nwrite = written;
    }
    
    return ret;
}

int StSslSocket::Writev(const iovec *iov, int iov_size, ssize_t* nwrite){
    // SSL doesn't support writev directly, write from first buffer
    if(iov_size > 0 && iov[0].iov_len > 0){
        return Write(iov[0].iov_base, iov[0].iov_len, nwrite);
    }
    return ERROR_SEND;
}

int StSslSocket::Close(){
    int ret = ERROR_SUCCESS;
    
    if(ssl){
        SSL_shutdown(ssl);
        SSL_free(ssl);
        ssl = NULL;
    }
    
    // Don't free shared_ssl_ctx, it's shared across all connections
    ssl_ctx = NULL;
    
    if(base_socket){
        base_socket->Close();
    }
    
    ssl_initialized = false;
    status = SocketDisconnected;
    
    return ret;
}

#endif // WITH_OPENSSL
