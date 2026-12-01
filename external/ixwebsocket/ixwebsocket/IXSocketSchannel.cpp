/*
 *  IXSocketSchannel.cpp
 *  Windows native TLS client backend (SSPI / Schannel). No external dependencies.
 */
#if defined(_WIN32) && defined(IXWEBSOCKET_USE_SCHANNEL)

#include "IXSocketSchannel.h"

#include "IXSocketConnect.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

#pragma comment(lib, "secur32.lib")
#pragma comment(lib, "crypt32.lib")

namespace ix
{
    namespace
    {
        std::string hexStatus(const char* what, SECURITY_STATUS status)
        {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "%s (0x%08lX)", what, static_cast<unsigned long>(status));
            return buf;
        }
    } // namespace

    SocketSchannel::SocketSchannel(const SocketTLSOptions& tlsOptions, int fd)
        : Socket(fd)
        , _tlsOptions(tlsOptions)
    {
        std::memset(&_cred, 0, sizeof(_cred));
        std::memset(&_ctx, 0, sizeof(_ctx));
    }

    SocketSchannel::~SocketSchannel()
    {
        SocketSchannel::close();
    }

    bool SocketSchannel::accept(std::string& errMsg)
    {
        errMsg = "TLS server mode is not supported by the Schannel backend";
        return false;
    }

    void SocketSchannel::releaseContext()
    {
        if (_hasCtx)
        {
            DeleteSecurityContext(&_ctx);
            _hasCtx = false;
        }
        if (_hasCred)
        {
            FreeCredentialsHandle(&_cred);
            _hasCred = false;
        }
        _encrypted.clear();
        _plain.clear();
    }

    bool SocketSchannel::sendAll(const char* data, size_t length)
    {
        size_t offset = 0;
        while (offset < length)
        {
            const int fd = _sockfd;
            if (fd == -1) return false;

            const int n = ::send(static_cast<SOCKET>(fd),
                                 data + offset,
                                 static_cast<int>(length - offset),
                                 0);
            if (n > 0)
            {
                offset += static_cast<size_t>(n);
            }
            else if (n < 0 && Socket::isWaitNeeded())
            {
                if (isReadyToWrite(10) == PollResultType::Error) return false;
            }
            else
            {
                return false;
            }
        }
        return true;
    }

    bool SocketSchannel::clientHandshake(const std::string& host,
                                         std::string& errMsg,
                                         const CancellationRequest& isCancellationRequested)
    {
        SCHANNEL_CRED credData{};
        credData.dwVersion = SCHANNEL_CRED_VERSION;
        // Server certificate is validated manually after the handshake so that
        // hostname validation / peer verification options can be honored.
        credData.dwFlags =
            SCH_USE_STRONG_CRYPTO | SCH_CRED_NO_DEFAULT_CREDS | SCH_CRED_MANUAL_CRED_VALIDATION;

        TimeStamp expiry;
        SECURITY_STATUS ss = AcquireCredentialsHandleA(nullptr,
                                                       const_cast<char*>(UNISP_NAME_A),
                                                       SECPKG_CRED_OUTBOUND,
                                                       nullptr,
                                                       &credData,
                                                       nullptr,
                                                       nullptr,
                                                       &_cred,
                                                       &expiry);
        if (ss != SEC_E_OK)
        {
            errMsg = hexStatus("Schannel: AcquireCredentialsHandle failed", ss);
            return false;
        }
        _hasCred = true;

        const DWORD reqFlags = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT |
                               ISC_REQ_CONFIDENTIALITY | ISC_RET_EXTENDED_ERROR |
                               ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM;
        DWORD retFlags = 0;

        // First call: produce ClientHello
        {
            SecBuffer outBuf{0, SECBUFFER_TOKEN, nullptr};
            SecBufferDesc outDesc{SECBUFFER_VERSION, 1, &outBuf};
            ss = InitializeSecurityContextA(&_cred,
                                            nullptr,
                                            const_cast<char*>(host.c_str()),
                                            reqFlags,
                                            0,
                                            0,
                                            nullptr,
                                            0,
                                            &_ctx,
                                            &outDesc,
                                            &retFlags,
                                            &expiry);
            if (ss != SEC_I_CONTINUE_NEEDED)
            {
                errMsg = hexStatus("Schannel: failed to start handshake", ss);
                return false;
            }
            _hasCtx = true;

            bool sent = true;
            if (outBuf.pvBuffer != nullptr && outBuf.cbBuffer > 0)
            {
                sent = sendAll(static_cast<const char*>(outBuf.pvBuffer), outBuf.cbBuffer);
                FreeContextBuffer(outBuf.pvBuffer);
            }
            if (!sent)
            {
                errMsg = "Schannel: failed to send ClientHello";
                return false;
            }
        }

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        bool needMore = true;
        char readBuf[16384];

        while (true)
        {
            if (isCancellationRequested())
            {
                errMsg = "Cancellation requested";
                return false;
            }
            if (std::chrono::steady_clock::now() > deadline)
            {
                errMsg = "Schannel: TLS handshake timed out";
                return false;
            }

            if (needMore)
            {
                const int fd = _sockfd;
                if (fd == -1)
                {
                    errMsg = "Schannel: socket closed during handshake";
                    return false;
                }
                const int n = ::recv(static_cast<SOCKET>(fd), readBuf, sizeof(readBuf), 0);
                if (n > 0)
                {
                    _encrypted.insert(_encrypted.end(), readBuf, readBuf + n);
                    needMore = false;
                }
                else if (n == 0)
                {
                    errMsg = "Schannel: connection closed during TLS handshake";
                    return false;
                }
                else if (Socket::isWaitNeeded())
                {
                    if (isReadyToRead(10) == PollResultType::Error)
                    {
                        errMsg = "Schannel: poll error during TLS handshake";
                        return false;
                    }
                    continue;
                }
                else
                {
                    errMsg = "Schannel: recv error during TLS handshake";
                    return false;
                }
            }

            SecBuffer inBufs[2];
            inBufs[0] = {static_cast<ULONG>(_encrypted.size()), SECBUFFER_TOKEN, _encrypted.data()};
            inBufs[1] = {0, SECBUFFER_EMPTY, nullptr};
            SecBufferDesc inDesc{SECBUFFER_VERSION, 2, inBufs};

            SecBuffer outBuf{0, SECBUFFER_TOKEN, nullptr};
            SecBufferDesc outDesc{SECBUFFER_VERSION, 1, &outBuf};

            ss = InitializeSecurityContextA(&_cred,
                                            &_ctx,
                                            const_cast<char*>(host.c_str()),
                                            reqFlags,
                                            0,
                                            0,
                                            &inDesc,
                                            0,
                                            &_ctx,
                                            &outDesc,
                                            &retFlags,
                                            &expiry);

            if (outBuf.pvBuffer != nullptr && outBuf.cbBuffer > 0)
            {
                const bool sent =
                    sendAll(static_cast<const char*>(outBuf.pvBuffer), outBuf.cbBuffer);
                FreeContextBuffer(outBuf.pvBuffer);
                if (!sent)
                {
                    errMsg = "Schannel: failed to send handshake data";
                    return false;
                }
            }

            if (ss == SEC_E_INCOMPLETE_MESSAGE)
            {
                needMore = true;
                continue;
            }

            if (ss == SEC_E_OK || ss == SEC_I_CONTINUE_NEEDED)
            {
                if (inBufs[1].BufferType == SECBUFFER_EXTRA && inBufs[1].cbBuffer > 0)
                {
                    const size_t extra = inBufs[1].cbBuffer;
                    _encrypted.erase(_encrypted.begin(), _encrypted.end() - extra);
                }
                else
                {
                    _encrypted.clear();
                }

                if (ss == SEC_E_OK) return true;

                needMore = _encrypted.empty();
                continue;
            }

            if (ss == SEC_I_INCOMPLETE_CREDENTIALS)
            {
                // Server asked for a client certificate; we have none. Retry without.
                _encrypted.clear();
                needMore = true;
                continue;
            }

            errMsg = hexStatus("Schannel: TLS handshake failed", ss);
            return false;
        }
    }

    bool SocketSchannel::validateServerCertificate(const std::string& host, std::string& errMsg)
    {
        if (_tlsOptions.isPeerVerifyDisabled()) return true;

        if (!_tlsOptions.isUsingSystemDefaults())
        {
            errMsg =
                "Schannel backend only supports caFile='SYSTEM' or 'NONE' "
                "(custom CA files are not supported)";
            return false;
        }

        PCCERT_CONTEXT cert = nullptr;
        SECURITY_STATUS ss =
            QueryContextAttributes(&_ctx, SECPKG_ATTR_REMOTE_CERT_CONTEXT, &cert);
        if (ss != SEC_E_OK || cert == nullptr)
        {
            errMsg = hexStatus("Schannel: server provided no certificate", ss);
            return false;
        }

        bool ok = false;
        PCCERT_CHAIN_CONTEXT chain = nullptr;
        CERT_CHAIN_PARA chainPara{};
        chainPara.cbSize = sizeof(chainPara);

        if (!CertGetCertificateChain(
                nullptr, cert, nullptr, cert->hCertStore, &chainPara, 0, nullptr, &chain))
        {
            errMsg = "Schannel: CertGetCertificateChain failed";
        }
        else
        {
            std::wstring wideHost;
            if (!_tlsOptions.disable_hostname_validation)
            {
                const int len =
                    MultiByteToWideChar(CP_UTF8, 0, host.c_str(), -1, nullptr, 0);
                if (len > 0)
                {
                    wideHost.resize(static_cast<size_t>(len));
                    MultiByteToWideChar(CP_UTF8, 0, host.c_str(), -1, &wideHost[0], len);
                }
            }

            SSL_EXTRA_CERT_CHAIN_POLICY_PARA sslPara{};
            sslPara.cbSize = sizeof(sslPara);
            sslPara.dwAuthType = AUTHTYPE_SERVER;
            if (_tlsOptions.disable_hostname_validation)
            {
                sslPara.fdwChecks = 0x00001000; // SECURITY_FLAG_IGNORE_CERT_CN_INVALID (wininet.h)
            }
            else
            {
                sslPara.pwszServerName = &wideHost[0];
            }

            CERT_CHAIN_POLICY_PARA policyPara{};
            policyPara.cbSize = sizeof(policyPara);
            policyPara.pvExtraPolicyPara = &sslPara;

            CERT_CHAIN_POLICY_STATUS policyStatus{};
            policyStatus.cbSize = sizeof(policyStatus);

            if (!CertVerifyCertificateChainPolicy(
                    CERT_CHAIN_POLICY_SSL, chain, &policyPara, &policyStatus))
            {
                errMsg = "Schannel: CertVerifyCertificateChainPolicy failed";
            }
            else if (policyStatus.dwError != 0)
            {
                char buf[96];
                std::snprintf(buf,
                              sizeof(buf),
                              "Schannel: server certificate rejected (0x%08lX)",
                              static_cast<unsigned long>(policyStatus.dwError));
                errMsg = buf;
            }
            else
            {
                ok = true;
            }
            CertFreeCertificateChain(chain);
        }

        CertFreeCertificateContext(cert);
        return ok;
    }

    bool SocketSchannel::connect(const std::string& host,
                                 int port,
                                 std::string& errMsg,
                                 const CancellationRequest& isCancellationRequested)
    {
        bool success = false;
        {
            std::lock_guard<std::mutex> lock(_mutex);

            _sockfd = SocketConnect::connect(host, port, errMsg, isCancellationRequested);
            if (_sockfd == -1) return false;

            success = clientHandshake(host, errMsg, isCancellationRequested) &&
                      validateServerCertificate(host, errMsg);

            if (success)
            {
                const SECURITY_STATUS ss =
                    QueryContextAttributes(&_ctx, SECPKG_ATTR_STREAM_SIZES, &_sizes);
                if (ss != SEC_E_OK)
                {
                    errMsg = hexStatus("Schannel: failed to query stream sizes", ss);
                    success = false;
                }
            }
        }

        if (!success)
        {
            close();
            return false;
        }
        return true;
    }

    void SocketSchannel::close()
    {
        {
            std::lock_guard<std::mutex> lock(_mutex);
            releaseContext();
        }
        Socket::close();
    }

    ssize_t SocketSchannel::send(char* buf, size_t nbyte)
    {
        std::lock_guard<std::mutex> lock(_mutex);

        if (!_hasCtx) return 0;
        if (nbyte == 0) return 0;

        const size_t chunk = std::min<size_t>(nbyte, _sizes.cbMaximumMessage);
        const size_t header = _sizes.cbHeader;
        const size_t trailer = _sizes.cbTrailer;

        std::vector<char> msg(header + chunk + trailer);
        std::memcpy(msg.data() + header, buf, chunk);

        SecBuffer bufs[4];
        bufs[0] = {static_cast<ULONG>(header), SECBUFFER_STREAM_HEADER, msg.data()};
        bufs[1] = {static_cast<ULONG>(chunk), SECBUFFER_DATA, msg.data() + header};
        bufs[2] = {static_cast<ULONG>(trailer), SECBUFFER_STREAM_TRAILER, msg.data() + header + chunk};
        bufs[3] = {0, SECBUFFER_EMPTY, nullptr};
        SecBufferDesc desc{SECBUFFER_VERSION, 4, bufs};

        if (EncryptMessage(&_ctx, 0, &desc, 0) != SEC_E_OK) return -1;

        const size_t total = bufs[0].cbBuffer + bufs[1].cbBuffer + bufs[2].cbBuffer;
        if (!sendAll(msg.data(), total)) return -1;

        return static_cast<ssize_t>(chunk);
    }

    ssize_t SocketSchannel::recv(void* buf, size_t nbyte)
    {
        std::lock_guard<std::mutex> lock(_mutex);

        if (!_hasCtx) return 0;

        while (true)
        {
            // Hand out previously decrypted data first
            if (!_plain.empty())
            {
                const size_t n = std::min(nbyte, _plain.size());
                std::memcpy(buf, _plain.data(), n);
                _plain.erase(_plain.begin(), _plain.begin() + n);
                return static_cast<ssize_t>(n);
            }

            bool needMore = _encrypted.empty();

            if (!needMore)
            {
                SecBuffer bufs[4];
                bufs[0] = {static_cast<ULONG>(_encrypted.size()), SECBUFFER_DATA, _encrypted.data()};
                bufs[1] = {0, SECBUFFER_EMPTY, nullptr};
                bufs[2] = {0, SECBUFFER_EMPTY, nullptr};
                bufs[3] = {0, SECBUFFER_EMPTY, nullptr};
                SecBufferDesc desc{SECBUFFER_VERSION, 4, bufs};

                const SECURITY_STATUS ss = DecryptMessage(&_ctx, &desc, 0, nullptr);

                if (ss == SEC_E_INCOMPLETE_MESSAGE)
                {
                    needMore = true;
                }
                else if (ss == SEC_E_OK)
                {
                    const char* extraPtr = nullptr;
                    size_t extraLen = 0;
                    for (int i = 1; i < 4; ++i)
                    {
                        if (bufs[i].BufferType == SECBUFFER_DATA && bufs[i].cbBuffer > 0)
                        {
                            const char* p = static_cast<const char*>(bufs[i].pvBuffer);
                            _plain.insert(_plain.end(), p, p + bufs[i].cbBuffer);
                        }
                        else if (bufs[i].BufferType == SECBUFFER_EXTRA)
                        {
                            extraLen = bufs[i].cbBuffer;
                            extraPtr = static_cast<const char*>(bufs[i].pvBuffer);
                        }
                    }
                    if (extraLen > 0)
                    {
                        std::vector<char> rest(extraPtr, extraPtr + extraLen);
                        _encrypted.swap(rest);
                    }
                    else
                    {
                        _encrypted.clear();
                    }
                    continue; // deliver plaintext (or keep decrypting if the record was empty)
                }
                else if (ss == SEC_I_CONTEXT_EXPIRED)
                {
                    return 0; // peer sent close_notify
                }
                else
                {
                    return -1; // includes SEC_I_RENEGOTIATE (unsupported) and hard errors
                }
            }

            if (needMore)
            {
                const int fd = _sockfd;
                if (fd == -1) return 0;

                char readBuf[16384];
                const int n = ::recv(static_cast<SOCKET>(fd), readBuf, sizeof(readBuf), 0);
                if (n > 0)
                {
                    _encrypted.insert(_encrypted.end(), readBuf, readBuf + n);
                    continue;
                }
                if (n == 0) return 0;

                // n < 0: WSAGetLastError() is left as-is (WSAEWOULDBLOCK or a real error)
                return -1;
            }
        }
    }
} // namespace ix

#endif
