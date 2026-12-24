#include "personagens_online.h"

#include <mongoc/mongoc.h>
#include <curl/curl.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace PersonagensOnline
{
namespace
{

const char* const NomeIni = "personagens-online.ini";
const char* const NomeLog = "personagens-online.log";

// Onde procurar a configuração. Além do nome certo, aceita os enganos comuns no
// Windows: o Bloco de Notas acrescentar .txt e o exemplo ser preenchido sem
// trocar o nome.
const char* const LugaresDoIni[] =
{
	NomeIni,
	"personagens-online.ini.txt",
	"personagens/personagens-online.ini",
	"personagens-online.exemplo.ini",
};
const char* const NomeDef = "personagens.def";

//==========================================================================
//
// Utilidades
//
//==========================================================================

std::string Minusculas(std::string s)
{
	for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
	return s;
}

std::string Aparar(const std::string& s)
{
	const char* espacos = " \t\r\n";
	auto a = s.find_first_not_of(espacos);
	if (a == std::string::npos) return "";
	return s.substr(a, s.find_last_not_of(espacos) - a + 1);
}

bool LerArquivo(const fs::path& caminho, std::string& saida)
{
	std::ifstream f(caminho, std::ios::binary);
	if (!f) return false;
	std::ostringstream ss;
	ss << f.rdbuf();
	saida = ss.str();
	return true;
}

// Grava num arquivo temporário e troca no fim, para nunca deixar um pela metade.
bool GravarArquivo(const fs::path& caminho, const std::string& dados)
{
	fs::path temp = caminho;
	temp += ".parte";
	{
		std::ofstream f(temp, std::ios::binary | std::ios::trunc);
		f.write(dados.data(), (std::streamsize)dados.size());
		f.close();
		if (!f) return false;
	}
	std::error_code ec;
	fs::rename(temp, caminho, ec);
	return !ec;
}

// O Bloco de Notas pode salvar em UTF-16 ("Unicode"). O que importa no ini é
// ASCII, mas os demais caracteres do plano básico também são convertidos.
std::string ParaUtf8(const std::string& s)
{
	if (s.compare(0, 3, "\xEF\xBB\xBF") == 0) return s.substr(3);
	bool le = s.compare(0, 2, "\xFF\xFE") == 0, be = s.compare(0, 2, "\xFE\xFF") == 0;
	if (!le && !be) return s;
	std::string r;
	for (size_t i = 2; i + 1 < s.size(); i += 2)
	{
		unsigned a = (unsigned char)s[i], b = (unsigned char)s[i + 1], c = le ? a | b << 8 : a << 8 | b;
		if (c < 0x80) r += (char)c;
		else if (c < 0x800) { r += (char)(0xC0 | c >> 6); r += (char)(0x80 | (c & 63)); }
		else { r += (char)(0xE0 | c >> 12); r += (char)(0x80 | (c >> 6 & 63)); r += (char)(0x80 | (c & 63)); }
	}
	return r;
}

//==========================================================================
//
// personagens-online.ini
//
// Leitor próprio porque o do motor rejeita o BOM que o Bloco de Notas pode
// gravar, e o arquivo é editado à mão. Só há comentário no começo da linha: a
// URL e as chaves podem conter '#' e ';'.
//
//==========================================================================

class Ini
{
	std::map<std::string, std::string> valores;

public:
	Ini() = default;

	explicit Ini(const std::string& texto)
	{
		std::istringstream ss(ParaUtf8(texto));
		std::string linha, secao;
		while (std::getline(ss, linha))
		{
			linha = Aparar(linha);
			if (linha.empty() || linha[0] == '#' || linha[0] == ';') continue;
			if (linha[0] == '[')
			{
				secao = Minusculas(Aparar(linha.substr(1, linha.find(']') - 1)));
				continue;
			}
			auto igual = linha.find('=');
			if (igual == std::string::npos) continue;
			auto valor = Aparar(linha.substr(igual + 1));
			if (valor.size() >= 2 && valor.front() == '"' && valor.back() == '"') valor = valor.substr(1, valor.size() - 2);
			valores[secao + "." + Minusculas(Aparar(linha.substr(0, igual)))] = valor;
		}
	}

	std::string Ler(const char* chave, const char* padrao = "") const
	{
		auto it = valores.find(chave);
		return it == valores.end() || it->second.empty() ? padrao : it->second;
	}
};

//==========================================================================
//
// Arquivos citados no personagens.def
//
//==========================================================================

// O conteúdo vem da rede: só aceita caminhos relativos, dentro da pasta de
// personagens, e só arquivos de modelo e imagem.
bool CaminhoSeguro(const std::string& caminho)
{
	if (caminho.empty() || caminho[0] == '/') return false;
	for (unsigned char c : caminho) if (c < 32 || c == ':') return false;
	std::istringstream ss(caminho);
	std::string parte;
	while (std::getline(ss, parte, '/')) if (parte.empty() || parte == "." || parte == "..") return false;
	return true;
}

bool ExtensaoConhecida(const std::string& caminho)
{
	auto ponto = caminho.rfind('.');
	if (ponto == std::string::npos) return false;
	auto ext = Minusculas(caminho.substr(ponto + 1));
	return ext == "glb" || ext == "png" || ext == "jpg" || ext == "jpeg";
}

std::vector<std::string> ArquivosCitados(const std::string& def)
{
	std::vector<std::string> lista;
	auto adicionar = [&](std::string token)
	{
		std::replace(token.begin(), token.end(), '\\', '/');
		while (token.compare(0, 2, "./") == 0) token.erase(0, 2);
		if (ExtensaoConhecida(token) && std::find(lista.begin(), lista.end(), token) == lista.end()) lista.push_back(token);
	};

	size_t i = 0, n = def.size();
	while (i < n)
	{
		if (def.compare(i, 2, "//") == 0)
		{
			i = std::min(def.find('\n', i), n);
		}
		else if (def.compare(i, 2, "/*") == 0)
		{
			auto fim = def.find("*/", i + 2);
			i = fim == std::string::npos ? n : fim + 2;
		}
		else if (def[i] == '"')
		{
			auto fim = std::min(def.find('"', i + 1), n);
			adicionar(def.substr(i + 1, fim - i - 1));
			i = fim + 1;
		}
		else if (strchr(" \t\r\n{}", def[i]))
		{
			i++;
		}
		else
		{
			auto fim = std::min(def.find_first_of(" \t\r\n{}\"", i), n);
			adicionar(def.substr(i, fim - i));
			i = fim;
		}
	}
	return lista;
}

//==========================================================================
//
// MongoDB
//
//==========================================================================

template<class T, void (*Destruir)(T*)> struct Destruidor { void operator()(T* p) const { Destruir(p); } };
template<class T, void (*Destruir)(T*)> using Dono = std::unique_ptr<T, Destruidor<T, Destruir>>;

std::string Juntar(char** nomes)
{
	std::string r;
	for (char** n = nomes; n && *n; n++) r += (r.empty() ? "" : ", ") + std::string(*n);
	bson_strfreev(nomes);
	return r.empty() ? "nada" : r;
}

// Para quando o campo configurado não existe: o texto de um .def é reconhecível.
bool PareceDef(const std::string& texto)
{
	auto t = Minusculas(texto);
	return t.find("model") != std::string::npos && t.find(".glb") != std::string::npos && t.find('{') != std::string::npos;
}

// Junta o campo de conteúdo de todos os documentos encontrados, em ordem de _id.
// Assim o site pode guardar um documento só ou um por personagem.
bool BuscarDef(const Ini& ini, const LogFunc& log, std::string& def, std::string& erro)
{
	mongoc_init();
	// Sem isto o driver escreve direto no stderr.
	mongoc_log_set_handler(nullptr, nullptr);

	bson_error_t e = {};
	auto url = ini.Ler("mongo.url");
	// Uma senha com @ sem codificar deslocaria o servidor na URL, e o driver
	// repetiria o resto da senha na mensagem de erro. O mesmo vale para as
	// mensagens dele sobre URL inválida, por isso não são mostradas.
	auto inicio = url.find("://");
	auto servidor = inicio == std::string::npos ? "" : url.substr(inicio + 3, url.find('/', inicio + 3) - inicio - 3);
	bool arrobaSobrando = std::count(servidor.begin(), servidor.end(), '@') > 1;
	Dono<mongoc_uri_t, mongoc_uri_destroy> uri(arrobaSobrando ? nullptr : mongoc_uri_new_with_error(url.c_str(), &e));
	if (!uri)
	{
		erro = "a url do [mongo] é inválida (na senha, caracteres como @ : / % precisam ir codificados, ex.: @ vira %40)";
		return false;
	}
	auto prazo = [&](const char* opcao, int ms)
	{
		if (!mongoc_uri_has_option(uri.get(), opcao)) mongoc_uri_set_option_as_int32(uri.get(), opcao, ms);
	};
	prazo(MONGOC_URI_SERVERSELECTIONTIMEOUTMS, 10000);
	prazo(MONGOC_URI_CONNECTTIMEOUTMS, 8000);
	prazo(MONGOC_URI_SOCKETTIMEOUTMS, 20000);

	const char* bancoDaUrl = mongoc_uri_get_database(uri.get());
	std::string banco = ini.Ler("mongo.banco"), colecao = ini.Ler("mongo.colecao"), campo = ini.Ler("mongo.campo");
	if (banco == "customduke" && colecao == "personagens" && campo == "conteudo")
	{
		// Valores do primeiro personagens-online.exemplo.ini, de antes de o site
		// existir. Quem copiou aquele arquivo não precisa editar o seu.
		banco = colecao = campo = "";
	}
	// Os nomes que o site customduke usa.
	if (banco.empty()) banco = bancoDaUrl ? bancoDaUrl : "test";
	if (colecao.empty()) colecao = "personagensDef";
	if (campo.empty()) campo = "content";
	std::string filtroTexto = ini.Ler("mongo.filtro", "{}");

	log(Nivel::Info, "MongoDB: lendo " + banco + "." + colecao + ", campo '" + campo + "', filtro " + filtroTexto);

	Dono<bson_t, bson_destroy> filtro(bson_new_from_json((const uint8_t*)filtroTexto.c_str(), (ssize_t)filtroTexto.size(), &e));
	if (!filtro)
	{
		erro = "o filtro do [mongo] não é um JSON válido: " + std::string(e.message);
		return false;
	}

	Dono<mongoc_client_t, mongoc_client_destroy> cliente(mongoc_client_new_from_uri_with_error(uri.get(), &e));
	if (!cliente)
	{
		erro = "MongoDB: " + std::string(e.message);
		return false;
	}
	Dono<mongoc_collection_t, mongoc_collection_destroy> col(mongoc_client_get_collection(cliente.get(), banco.c_str(), colecao.c_str()));
	Dono<bson_t, bson_destroy> opcoes(BCON_NEW("sort", "{", "_id", BCON_INT32(1), "}"));
	Dono<mongoc_cursor_t, mongoc_cursor_destroy> cursor(mongoc_collection_find_with_opts(col.get(), filtro.get(), opcoes.get(), nullptr));

	int documentos = 0, comConteudo = 0;
	std::string campos;	// do primeiro documento, para explicar um nome de campo errado
	const bson_t* doc;
	while (mongoc_cursor_next(cursor.get(), &doc))
	{
		bson_iter_t raiz, valor;
		if (documentos++ == 0 && bson_iter_init(&raiz, doc))
		{
			while (bson_iter_next(&raiz)) campos += (campos.empty() ? "" : ", ") + std::string(bson_iter_key(&raiz));
		}
		std::string texto;
		uint32_t tamanho = 0;
		if (bson_iter_init(&raiz, doc) && bson_iter_find_descendant(&raiz, campo.c_str(), &valor) && BSON_ITER_HOLDS_UTF8(&valor))
		{
			const char* t = bson_iter_utf8(&valor, &tamanho);
			texto.assign(t, tamanho);
		}
		else if (bson_iter_init(&raiz, doc))
		{
			while (bson_iter_next(&raiz))
			{
				if (!BSON_ITER_HOLDS_UTF8(&raiz)) continue;
				const char* t = bson_iter_utf8(&raiz, &tamanho);
				texto.assign(t, tamanho);
				if (PareceDef(texto))
				{
					log(Nivel::Aviso, "MongoDB: um documento não tem o campo '" + campo + "'; usando '" + bson_iter_key(&raiz) + "'");
					break;
				}
				texto.clear();
			}
		}
		if (texto.empty()) continue;
		def += texto + '\n';
		comConteudo++;
	}
	if (mongoc_cursor_error(cursor.get(), &e))
	{
		erro = "MongoDB: " + std::string(e.message);
		if (e.domain == MONGOC_ERROR_SERVER_SELECTION) erro += " (no Atlas, confira se o seu IP está liberado em Network Access)";
		return false;
	}
	log(Nivel::Info, "MongoDB: " + std::to_string(documentos) + " documento(s), " + std::to_string(comConteudo) + " com conteúdo");
	if (comConteudo == 0)
	{
		if (documentos == 0)
		{
			erro = "MongoDB: nenhum documento em " + banco + "." + colecao + " com o filtro " + filtroTexto;
			// Mostra o que existe, para corrigir o ini. O usuário pode não ter
			// permissão para listar; nesse caso fica só a mensagem acima.
			Dono<mongoc_database_t, mongoc_database_destroy> bd(mongoc_client_get_database(cliente.get(), banco.c_str()));
			if (char** nomes = mongoc_database_get_collection_names_with_opts(bd.get(), nullptr, &e)) erro += "; coleções em " + banco + ": " + Juntar(nomes);
			if (char** nomes = mongoc_client_get_database_names_with_opts(cliente.get(), nullptr, &e)) erro += "; bancos: " + Juntar(nomes);
		}
		else erro = "MongoDB: os documentos de " + banco + "." + colecao + " não têm o campo de texto '" + campo + "' (campos encontrados: " + campos + ")";
		return false;
	}
	return true;
}

//==========================================================================
//
// S3
//
//==========================================================================

class S3
{
	const std::atomic<bool>& cancelar;
	Dono<CURL, curl_easy_cleanup> curl;
	std::string chave, segredo, token, regiao, base;
	std::function<void(int64_t)> aoReceber;	// bytes do arquivo atual que já chegaram

	static size_t AoReceber(char* dados, size_t tam, size_t n, void* f)
	{
		((std::ofstream*)f)->write(dados, (std::streamsize)(tam * n));
		return *(std::ofstream*)f ? tam * n : 0;
	}

	static size_t AoReceberCabecalho(char* dados, size_t tam, size_t n, void* etag)
	{
		std::string linha(dados, tam * n);
		if (Minusculas(linha.substr(0, 5)) == "etag:") *(std::string*)etag = Aparar(linha.substr(5));
		return tam * n;
	}

	static int AoProgredir(void* ponteiro, curl_off_t, curl_off_t recebido, curl_off_t, curl_off_t)
	{
		auto s3 = (S3*)ponteiro;
		if (s3->aoReceber) s3->aoReceber(recebido);
		return s3->cancelar ? 1 : 0;
	}

	// Opções comuns a todo pedido. Devolve os cabeçalhos, que quem chama libera.
	curl_slist* Preparar(const std::string& url, const std::string& etag)
	{
		CURL* c = curl.get();
		curl_easy_reset(c);
		curl_easy_setopt(c, CURLOPT_URL, url.c_str());
		curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https,http");
		curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
		curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
		// Desiste se ficar 20 s abaixo de 1 KB/s; arquivos grandes não têm prazo.
		curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1024L);
		curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 20L);
		curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
		curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, AoProgredir);
		curl_easy_setopt(c, CURLOPT_XFERINFODATA, this);

		curl_slist* cabecalhos = nullptr;
		if (!etag.empty()) cabecalhos = curl_slist_append(cabecalhos, ("If-None-Match: " + etag).c_str());
		if (!chave.empty())
		{
			curl_easy_setopt(c, CURLOPT_AWS_SIGV4, ("aws:amz:" + regiao + ":s3").c_str());
			curl_easy_setopt(c, CURLOPT_USERNAME, chave.c_str());
			curl_easy_setopt(c, CURLOPT_PASSWORD, segredo.c_str());
			if (!token.empty()) cabecalhos = curl_slist_append(cabecalhos, ("x-amz-security-token: " + token).c_str());
		}
		curl_easy_setopt(c, CURLOPT_HTTPHEADER, cabecalhos);
		return cabecalhos;
	}

	static std::string Codificar(const std::string& caminho)
	{
		std::string r;
		char hex[4];
		for (unsigned char c : caminho)
		{
			if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("-_.~/", c)) r += (char)c;
			else
			{
				snprintf(hex, sizeof hex, "%%%02X", c);
				r += hex;
			}
		}
		return r;
	}

public:
	S3(const Ini& ini, const std::atomic<bool>& cancelar_) : cancelar(cancelar_)
	{
		curl_global_init(CURL_GLOBAL_DEFAULT);
		curl.reset(curl_easy_init());
		chave = ini.Ler("s3.access_key_id");
		segredo = ini.Ler("s3.secret_access_key");
		token = ini.Ler("s3.session_token");
		regiao = ini.Ler("s3.regiao", "us-east-1");
		auto bucket = ini.Ler("s3.bucket", "custom-duke");
		auto endpoint = ini.Ler("s3.endpoint");
		if (endpoint.empty()) base = "https://" + bucket + ".s3." + regiao + ".amazonaws.com/";
		else
		{
			while (endpoint.back() == '/') endpoint.pop_back();
			base = endpoint + "/" + bucket + "/";
		}
		// A pasta em que o site grava. "/" no ini significa a raiz do bucket.
		auto prefixo = ini.Ler("s3.prefixo", "personagens/");
		while (!prefixo.empty() && prefixo[0] == '/') prefixo.erase(0, 1);
		if (!prefixo.empty() && prefixo.back() != '/') prefixo += '/';
		base += Codificar(prefixo);
	}

	std::string Url(const std::string& arquivo) const { return base + Codificar(arquivo); }

	enum class Resultado { Baixado, SemMudanca, Falhou };

	// Pergunta o tamanho do arquivo, sem baixar. "tamanho" fica 0 se o servidor não
	// disser e "igual" diz se a versão do "etag" ainda vale. Devolve false se o
	// servidor não respondeu; o motivo aparece ao baixar.
	bool Consultar(const std::string& arquivo, const std::string& etag, int64_t& tamanho, bool& igual)
	{
		CURL* c = curl.get();
		tamanho = 0;
		igual = false;
		if (!c) return false;
		auto cabecalhos = Preparar(Url(arquivo), etag);
		curl_easy_setopt(c, CURLOPT_NOBODY, 1L);
		CURLcode rc = curl_easy_perform(c);
		long status = 0;
		curl_off_t n = 0;
		curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
		curl_easy_getinfo(c, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &n);
		curl_slist_free_all(cabecalhos);
		if (rc != CURLE_OK) return false;
		igual = status == 304;
		if (status == 200 && n > 0) tamanho = n;
		return true;
	}

	// "etag" entra com a versão que já está no disco (ou vazio) e sai com a nova.
	// "receber" acompanha os bytes que chegam.
	Resultado Baixar(const std::string& arquivo, const fs::path& destino, std::string& etag, std::string& erro, const std::function<void(int64_t)>& receber)
	{
		CURL* c = curl.get();
		if (!c)
		{
			erro = "não foi possível iniciar a libcurl";
			return Resultado::Falhou;
		}
		fs::path temp = destino;
		temp += ".parte";
		std::ofstream saida(temp, std::ios::binary | std::ios::trunc);
		if (!saida)
		{
			erro = "não foi possível gravar em " + temp.u8string();
			return Resultado::Falhou;
		}

		std::string novoEtag;
		char detalhe[CURL_ERROR_SIZE] = "";
		auto cabecalhos = Preparar(Url(arquivo), etag);
		curl_easy_setopt(c, CURLOPT_ERRORBUFFER, detalhe);
		curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, AoReceber);
		curl_easy_setopt(c, CURLOPT_WRITEDATA, &saida);
		curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, AoReceberCabecalho);
		curl_easy_setopt(c, CURLOPT_HEADERDATA, &novoEtag);

		aoReceber = receber;
		CURLcode rc = curl_easy_perform(c);
		aoReceber = nullptr;
		curl_easy_setopt(c, CURLOPT_ERRORBUFFER, nullptr);	// "detalhe" some ao sair daqui
		long status = 0;
		curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
		curl_slist_free_all(cabecalhos);
		saida.close();

		std::error_code ec;
		if (rc == CURLE_OK && status == 200 && saida)
		{
			fs::rename(temp, destino, ec);
			if (!ec)
			{
				etag = novoEtag;
				return Resultado::Baixado;
			}
			erro = "não foi possível gravar " + destino.u8string();
		}
		else if (rc == CURLE_OK && status == 304)
		{
			fs::remove(temp, ec);
			return Resultado::SemMudanca;
		}
		else if (rc != CURLE_OK)
		{
			erro = detalhe[0] ? detalhe : curl_easy_strerror(rc);
		}
		else
		{
			// O S3 responde os erros em XML, com o motivo em <Code>.
			std::string corpo, codigo;
			LerArquivo(temp, corpo);
			auto a = corpo.find("<Code>"), b = corpo.find("</Code>");
			if (a != std::string::npos && b != std::string::npos && b > a) codigo = " " + corpo.substr(a + 6, b - a - 6);
			erro = "HTTP " + std::to_string(status) + codigo;
			if (status == 301 || codigo == " AuthorizationHeaderMalformed") erro += " (confira a regiao no ini)";
			else if (codigo == " AccessDenied") erro += " (arquivo inexistente ou chave sem permissão s3:GetObject)";
		}
		fs::remove(temp, ec);
		return Resultado::Falhou;
	}
};

//==========================================================================
//
// Versões (ETag) dos arquivos já baixados, uma por linha: etag <tab> url.
// A URL entra junto para trocar de bucket não reaproveitar arquivo errado.
//
//==========================================================================

std::map<std::string, std::string> LerEtags(const fs::path& caminho)
{
	std::map<std::string, std::string> etags;
	std::string texto, linha;
	LerArquivo(caminho, texto);
	std::istringstream ss(texto);
	while (std::getline(ss, linha))
	{
		auto tab = linha.find('\t');
		if (tab != std::string::npos) etags[linha.substr(tab + 1)] = linha.substr(0, tab);
	}
	return etags;
}

bool GravarEtags(const fs::path& caminho, const std::map<std::string, std::string>& etags)
{
	std::string texto;
	for (auto& par : etags) texto += par.second + "\t" + par.first + "\n";
	return GravarArquivo(caminho, texto);
}

//==========================================================================
//
// A busca, em segundo plano
//
//==========================================================================

class Busca
{
	std::thread thread;
	std::mutex trava;
	std::vector<std::pair<Nivel, std::string>> mensagens;
	Andamento progresso;
	std::string resultado;
	std::atomic<bool> cancelar{ false }, terminou{ false };
	std::ofstream arquivoLog;	// ao lado do executável, fácil de achar e de enviar

	void Log(Nivel nivel, const std::string& texto)
	{
		std::lock_guard<std::mutex> l(trava);
		mensagens.emplace_back(nivel, texto);
		arquivoLog << (nivel == Nivel::Erro ? "ERRO: " : nivel == Nivel::Aviso ? "AVISO: " : "") << texto << std::endl;
	}

	void Progresso(const Andamento& a)
	{
		std::lock_guard<std::mutex> l(trava);
		progresso = a;
	}

	// Cabeçalho do GLB: "glTF", versão e tamanho total, em little endian.
	void ConferirGlb(const std::string& nome, const fs::path& caminho)
	{
		if (Minusculas(nome).rfind(".glb") != nome.size() - 4) return;
		unsigned char c[12] = {};
		std::ifstream f(caminho, std::ios::binary);
		f.read((char*)c, sizeof c);
		std::error_code ec;
		auto tamanho = fs::file_size(caminho, ec);
		uint32_t declarado = c[8] | c[9] << 8 | c[10] << 16 | (uint32_t)c[11] << 24;
		if (memcmp(c, "glTF", 4) != 0) Log(Nivel::Erro, "S3: " + nome + ": o conteúdo não é um GLB; envie o arquivo de novo pelo site");
		else if (declarado > tamanho) Log(Nivel::Erro, "S3: " + nome + ": o GLB está incompleto (" + std::to_string(tamanho) + " de " + std::to_string(declarado) + " bytes); envie de novo pelo site");
	}

	void BaixarArquivos(const Ini& ini, const std::string& def, const fs::path& raiz, const fs::path& arquivos)
	{
		S3 s3(ini, cancelar);
		auto etags = LerEtags(raiz / "etags.txt");
		auto lista = ArquivosCitados(def);
		Log(Nivel::Info, "S3: " + std::to_string(lista.size()) + " arquivo(s) citado(s) no personagens.def, em " + s3.Url(""));
		int baixados = 0, iguais = 0, falhas = 0;

		// Primeiro os tamanhos, para a porcentagem valer para o conjunto.
		struct Pendente { std::string nome, etag; fs::path destino; bool jaExiste; int64_t tamanho; };
		std::vector<Pendente> pendentes;
		Andamento a;
		bool responde = true;
		for (auto& nome : lista)
		{
			if (cancelar) return;
			if (!CaminhoSeguro(nome))
			{
				Log(Nivel::Aviso, "caminho recusado no personagens.def: " + nome);
				falhas++;
				continue;
			}
			std::error_code ec;
			Pendente p;
			p.nome = nome;
			p.destino = arquivos / fs::u8path(nome);
			p.jaExiste = fs::is_regular_file(p.destino, ec);
			if (p.jaExiste) p.etag = etags[s3.Url(nome)];
			p.tamanho = 0;
			bool igual = false;
			if (responde) responde = s3.Consultar(nome, p.etag, p.tamanho, igual);
			if (igual)
			{
				iguais++;
				continue;
			}
			a.total += p.tamanho;
			pendentes.push_back(p);
		}

		a.baixando = true;
		a.arquivos = (int)pendentes.size();
		int64_t anteriores = 0;		// bytes dos arquivos que já terminaram
		for (auto& p : pendentes)
		{
			if (cancelar) return;
			a.arquivo++;
			a.baixado = anteriores;
			Progresso(a);
			std::error_code ec;
			fs::create_directories(p.destino.parent_path(), ec);
			auto& nome = p.nome;
			auto& destino = p.destino;
			bool jaExiste = p.jaExiste;
			auto url = s3.Url(nome);
			std::string etag = p.etag, erro;
			auto receber = [&](int64_t bytes)
			{
				a.baixado = anteriores + std::min(bytes, p.tamanho);
				Progresso(a);
			};
			switch (s3.Baixar(nome, destino, etag, erro, receber))
			{
			case S3::Resultado::Baixado:
				etags[url] = etag;
				GravarEtags(raiz / "etags.txt", etags);
				baixados++;
				Log(Nivel::Info, "S3: " + nome + ": baixado");
				ConferirGlb(nome, destino);
				break;
			case S3::Resultado::SemMudanca:
				iguais++;
				break;
			case S3::Resultado::Falhou:
				falhas++;
				if (!cancelar) Log(Nivel::Erro, "S3: " + nome + ": " + erro + (jaExiste ? "; usando a cópia já baixada" : ""));
				break;
			}
			anteriores += p.tamanho;
		}
		Log(falhas ? Nivel::Aviso : Nivel::Info, std::to_string(baixados) + " arquivo(s) baixado(s), " +
			std::to_string(iguais) + " sem mudança, " + std::to_string(falhas) + " com falha");
	}

	void Rodar(const std::string& pasta)
	{
		auto base = fs::u8path(pasta);
		arquivoLog.open(base / NomeLog, std::ios::trunc);

		Ini ini;
		std::string usado, texto;
		for (auto lugar : LugaresDoIni)
		{
			if (!LerArquivo(base / lugar, texto)) continue;
			Ini lido(texto);
			bool preenchido = !lido.Ler("mongo.url").empty();
			// Um ini sem a url só conta se for o de nome certo.
			if (!preenchido && (lugar != NomeIni || !usado.empty())) continue;
			ini = lido;
			usado = lugar;
			if (preenchido) break;
		}
		if (usado.empty())
		{
			Log(Nivel::Info, std::string("desligado: não há ") + NomeIni + " em " + pasta);
			return;
		}
		Log(usado == NomeIni ? Nivel::Info : Nivel::Aviso, "usando a configuração de " + pasta + usado);

		auto raiz = base / "personagens-online", arquivos = raiz / "arquivos";
		auto arquivoDef = arquivos / NomeDef;
		std::error_code ec;

		std::string def, erro;
		if (ini.Ler("mongo.url").empty())
		{
			erro = std::string("falta a url do [mongo] no ") + NomeIni;
			Log(Nivel::Erro, erro);
		}
		else
		{
			if (!BuscarDef(ini, [this](Nivel n, const std::string& t) { Log(n, t); }, def, erro)) Log(Nivel::Erro, erro);
			else if (fs::create_directories(arquivos, ec); ec)
			{
				Log(Nivel::Erro, "não foi possível criar a pasta " + arquivos.u8string());
			}
			else
			{
				// O .def entra por último, quando os arquivos que ele cita já chegaram.
				BaixarArquivos(ini, def, raiz, arquivos);
				if (!cancelar && !GravarArquivo(arquivoDef, def)) Log(Nivel::Erro, "não foi possível gravar " + arquivoDef.u8string());
			}
		}
		if (fs::is_regular_file(arquivoDef, ec))
		{
			if (!erro.empty()) Log(Nivel::Aviso, "usando os personagens da última busca que funcionou");
			resultado = arquivos.u8string();
		}
		else Log(Nivel::Aviso, "sem personagens online; usando a pasta personagens");
	}

public:
	explicit Busca(const std::string& pasta)
	{
		thread = std::thread([this, pasta]
		{
			try { Rodar(pasta); }
			catch (const std::exception& e) { Log(Nivel::Erro, e.what()); }
			terminou = true;
		});
	}

	~Busca()
	{
		cancelar = true;
		if (thread.joinable()) thread.join();
	}

	std::string Esperar(const LogFunc& log, const std::function<void(const Andamento&)>& aoProgredir)
	{
		for (bool fim = false; !fim; )
		{
			fim = terminou;
			Andamento atual;
			std::vector<std::pair<Nivel, std::string>> novas;
			{
				std::lock_guard<std::mutex> l(trava);
				novas.swap(mensagens);
				atual = progresso;
			}
			for (auto& m : novas) log(m.first, m.second);
			if (fim) break;
			// Chamada também sem novidade, para a janela não parecer travada.
			aoProgredir(atual);
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
		}
		thread.join();
		return resultado;
	}
};

std::unique_ptr<Busca> atual;
fs::path caminhoLog;

} // namespace

void Iniciar(const std::string& pasta)
{
	atual.reset();
	caminhoLog = fs::u8path(pasta) / NomeLog;
	atual = std::make_unique<Busca>(pasta);
}

std::string Esperar(const LogFunc& log, const std::function<void(const Andamento&)>& progresso)
{
	// Sai de "atual" já aqui: se "progresso" lançar, o destrutor cancela a busca.
	auto busca = std::move(atual);
	return busca ? busca->Esperar(log, progresso) : "";
}

void Registrar(const std::string& texto)
{
	if (caminhoLog.empty()) return;
	std::ofstream(caminhoLog, std::ios::app) << texto << std::endl;
}

} // namespace PersonagensOnline
