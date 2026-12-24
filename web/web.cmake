# Opções de link do build para o navegador. Incluído por source/CMakeLists.txt.

set_target_properties( ${PROJECT_NAME} PROPERTIES SUFFIX ".js" )

target_link_options( ${PROJECT_NAME} PRIVATE
	-fwasm-exceptions
	-sUSE_SDL=2
	-sMIN_WEBGL_VERSION=2
	-sMAX_WEBGL_VERSION=2
	-sALLOW_MEMORY_GROWTH=1
	-sINITIAL_MEMORY=268435456
	-sMAXIMUM_MEMORY=4294967296
	-sSTACK_SIZE=8388608
	-sMODULARIZE=1
	-sEXPORT_NAME=criarRaze
	-sENVIRONMENT=web
	-sEXIT_RUNTIME=0
	-sFORCE_FILESYSTEM=1
	-sEXPORTED_RUNTIME_METHODS=FS,IDBFS,callMain
	-sINVOKE_RUN=0
	-lidbfs.js
)

# O ZMusic é estático e deixa o libsndfile por conta de quem faz o link.
find_library( WEB_SNDFILE sndfile REQUIRED )
target_link_libraries( ${PROJECT_NAME} ${WEB_SNDFILE} )

option( WEB_DEPURAR "Keep function names in the wasm, for readable stack traces" OFF )
if( WEB_DEPURAR )
	target_link_options( ${PROJECT_NAME} PRIVATE --profiling-funcs -sASSERTIONS=1 )
endif()
