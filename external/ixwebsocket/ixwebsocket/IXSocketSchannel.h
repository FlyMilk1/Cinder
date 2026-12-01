/*
 *  IXSocketSchannel.h
 *  Windows native TLS client backend (SSPI / Schannel). No external dependencies.
 */
#if defined(_WIN32) && defined(IXWEBSOCKET_USE_SCHANNEL)

#pragma once

#include "IXCancellationRequest.h"
#include "IXNetSystem.h"
#include "IXSocket.h"
#include "IXSocketTLSOptions.h"

#include <mutex>
#include <string>
#include <vector>

#ifndef SECURITY_WIN32
#define SECURITY_WIN32
#endif
#include <windows.h>
#include <wincrypt.h>
#include <schannel.h>
#include <security.h>

namespace ix
{
    class SocketSchannel final : public Socket
    {
    public:
        SocketSchannel(const SocketTLSOptions& tlsOptions, int fd = -1);
        ~SocketSchannel();

        virtual bool accept(std::string& errMsg) final;

        virtual bool connect(const std::string& host,
                             int port,
                             std::string& errMsg,
                             const CancellationRequest& isCancellationRequested) final;
        virtual void close() final;

        virtual ssize_t send(char* buffer, size_t length) final;
        virtual ssize_t recv(void* buffer, size_t length) final;

    private:
        bool clientHandshake(const std::string& host,
                             std::string& errMsg,
                             const CancellationRequest& isCancellationRequested);
        bool validateServerCertificate(const std::string& host, std::string& errMsg);
        bool sendAll(const char* data, size_t length);
        void releaseContext();

        SocketTLSOptions _tlsOptions;
        std::mutex _mutex;

        CredHandle _cred;
        CtxtHandle _ctx;
        bool _hasCred = false;
        bool _hasCtx = false;
        SecPkgContext_StreamSizes _sizes{};

        std::vector<char> _encrypted; // received ciphertext not yet decrypted
        std::vector<char> _plain;     // decrypted data not yet handed to the caller
    };
} // namespace ix

#endif
