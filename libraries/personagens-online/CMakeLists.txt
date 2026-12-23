# raze-duke3d: busca o personagens.def (MongoDB) e os modelos GLB (S3) na
# abertura do jogo. Usa o driver C oficial do MongoDB e a libcurl, baixados na
# configuração (versão e SHA-256 fixos) e ligados estaticamente.

include( FetchContent )

if( WIN32 )
	set( PO_MONGO_SSL WINDOWS )
else()
	set( PO_MONGO_SSL OPENSSL )
endif()

# O SOURCE_SUBDIR inexistente faz o MakeAvailable só baixar; os projetos entram
# abaixo com EXCLUDE_FROM_ALL, para compilar apenas as bibliotecas usadas.
FetchContent_Declare( po_mongoc
	URL https://github.com/mongodb/mongo-c-driver/releases/download/2.6.1/mongo-c-driver-2.6.1.tar.gz
	URL_HASH SHA256=3bf874a0c3070c5fb2790182cf556404244f51f77290f936618ac18cd99383b0
	SOURCE_SUBDIR nao-usado )
FetchContent_Declare( po_curl
	URL https://github.com/curl/curl/releases/download/curl-8_24_0/curl-8.24.0.tar.xz
	URL_HASH SHA256=fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174
	SOURCE_SUBDIR nao-usado )
FetchContent_MakeAvailable( po_mongoc po_curl )

set( CMAKE_POLICY_DEFAULT_CMP0077 NEW )
set( CMAKE_POLICY_DEFAULT_CMP0091 NEW )

# As bibliotecas escolhem sozinhas a versão do Windows e as APIs ANSI/Unicode.
if( MSVC )
	string( REPLACE "/D_WIN32_WINNT=0x0600" "/D_WIN32_WINNT=0x0A00" CMAKE_C_FLAGS "${CMAKE_C_FLAGS}" )
	string( REPLACE "/DUNICODE /D_UNICODE" "" CMAKE_C_FLAGS "${CMAKE_C_FLAGS}" )
endif()

set( BUILD_TESTING OFF )

# MongoDB. Estas opções são lidas do cache pelo projeto.
set( ENABLE_SHARED OFF CACHE BOOL "" FORCE )
set( ENABLE_STATIC BUILD_ONLY CACHE STRING "" FORCE )
set( ENABLE_TESTS OFF CACHE BOOL "" FORCE )
set( ENABLE_EXAMPLES OFF CACHE BOOL "" FORCE )
set( ENABLE_UNINSTALL OFF CACHE BOOL "" FORCE )
set( ENABLE_SRV ON CACHE BOOL "" FORCE )
set( ENABLE_SSL ${PO_MONGO_SSL} CACHE STRING "" FORCE )
set( ENABLE_SASL OFF CACHE STRING "" FORCE )
set( ENABLE_ZLIB OFF CACHE STRING "" FORCE )
set( ENABLE_ZSTD OFF CACHE STRING "" FORCE )
set( ENABLE_SNAPPY OFF CACHE STRING "" FORCE )
set( ENABLE_CLIENT_SIDE_ENCRYPTION OFF CACHE STRING "" FORCE )
set( ENABLE_MONGODB_AWS_AUTH OFF CACHE STRING "" FORCE )
set( USE_BUNDLED_UTF8PROC ON CACHE BOOL "" FORCE )
add_subdirectory( ${po_mongoc_SOURCE_DIR} ${po_mongoc_BINARY_DIR} EXCLUDE_FROM_ALL )

# curl: só HTTP e HTTPS, com o TLS do sistema.
set( BUILD_CURL_EXE OFF )
set( BUILD_SHARED_LIBS OFF )
set( BUILD_STATIC_LIBS ON )
set( BUILD_LIBCURL_DOCS OFF )
set( BUILD_MISC_DOCS OFF )
set( BUILD_EXAMPLES OFF )
set( ENABLE_CURL_MANUAL OFF )
set( CURL_DISABLE_INSTALL ON )
set( CURL_ENABLE_EXPORT_TARGET OFF )
set( HTTP_ONLY ON )
set( CURL_ZLIB OFF CACHE STRING "" FORCE )
set( CURL_BROTLI OFF CACHE STRING "" FORCE )
set( CURL_ZSTD OFF CACHE STRING "" FORCE )
set( USE_NGHTTP2 OFF )
set( USE_LIBIDN2 OFF )
set( CURL_USE_LIBPSL OFF )
set( CURL_USE_LIBSSH2 OFF )
if( WIN32 )
	set( CURL_USE_SCHANNEL ON )
	set( CURL_USE_OPENSSL OFF )
else()
	set( CURL_USE_OPENSSL ON )
endif()
add_subdirectory( ${po_curl_SOURCE_DIR} ${po_curl_BINARY_DIR} EXCLUDE_FROM_ALL )

find_package( Threads REQUIRED )
add_library( personagens-online STATIC personagens_online.cpp personagens_online.h )
target_include_directories( personagens-online PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} )
target_link_libraries( personagens-online PRIVATE mongoc::static CURL::libcurl_static Threads::Threads )

add_executable( personagens-online-teste EXCLUDE_FROM_ALL teste.cpp )
target_link_libraries( personagens-online-teste PRIVATE personagens-online )
