// Certificates of the system, for the OpenSSL built into the portable Linux package.
#pragma once
#ifdef CATUI_PORTABLE
#include <cstdlib>
#include <unistd.h>
#endif

namespace catui {

// Call it before using curl.
inline void find_certificates() {
#ifdef CATUI_PORTABLE
    for (const char* file : {"/etc/ssl/certs/ca-certificates.crt",  // Debian, Ubuntu, Arch
                             "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",  // Fedora, RHEL
                             "/etc/pki/tls/certs/ca-bundle.crt",
                             "/etc/ssl/ca-bundle.pem",  // openSUSE
                             "/var/lib/ca-certificates/ca-bundle.pem", "/etc/ssl/cert.pem"})
        if (access(file, R_OK) == 0) return void(setenv("SSL_CERT_FILE", file, 0));
#endif
}

}  // namespace catui
