# Builds curl as a static library, for Windows and the portable Linux package.
include(FetchContent)
set(BUILD_CURL_EXE OFF)
set(BUILD_SHARED_LIBS OFF)
set(BUILD_STATIC_LIBS ON)
set(BUILD_TESTING OFF)
set(BUILD_EXAMPLES OFF)
set(BUILD_LIBCURL_DOCS OFF)
set(BUILD_MISC_DOCS OFF)
set(ENABLE_CURL_MANUAL OFF)
set(CURL_DISABLE_INSTALL ON)
if(WIN32)
  set(CURL_USE_SCHANNEL ON)  # uses the certificates of the system
else()
  set(CURL_USE_OPENSSL ON)
  set(OPENSSL_USE_STATIC_LIBS ON)
  set(CURL_DISABLE_OPENSSL_AUTO_LOAD_CONFIG ON)  # it may be for another version of OpenSSL
  # Each distribution keeps its certificates elsewhere, see core/certificates.hpp.
  # These have to be in the cache, curl ignores normal variables for them.
  set(CURL_CA_BUNDLE none CACHE STRING "" FORCE)
  set(CURL_CA_PATH none CACHE STRING "" FORCE)
  set(CURL_CA_FALLBACK ON CACHE BOOL "" FORCE)
endif()
set(CURL_USE_LIBPSL OFF)
set(CURL_USE_LIBSSH2 OFF)
set(CURL_ZLIB OFF)
set(CURL_BROTLI OFF)
set(CURL_ZSTD OFF)
set(USE_NGHTTP2 OFF)
set(USE_LIBIDN2 OFF)
string(REPLACE "." "_" curl_tag "${CURL_VERSION}")
FetchContent_Declare(CURL URL https://github.com/curl/curl/releases/download/curl-${curl_tag}/curl-${CURL_VERSION}.tar.xz
  URL_HASH SHA256=${CURL_SHA256})
FetchContent_MakeAvailable(CURL)
