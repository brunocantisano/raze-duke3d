#pragma once

// raze-duke3d: busca os personagens do site quando o jogo abre.
//
// O personagens.def vem de um banco MongoDB e os arquivos que ele cita (.glb e
// texturas) vêm de um bucket S3. O acesso é configurado no arquivo
// personagens-online.ini, ao lado do raze.exe. Sem esse arquivo, nada acontece.
//
// Tudo é gravado em personagens-online/arquivos. Se a rede falhar, o jogo usa a
// última cópia baixada.

#include <cstdint>
#include <functional>
#include <string>

namespace PersonagensOnline
{
	enum class Nivel { Info, Aviso, Erro };
	using LogFunc = std::function<void(Nivel, const std::string&)>;

	// Em que ponto está a busca.
	struct Andamento
	{
		bool baixando = false;			// false: ainda falando com o banco ou conferindo versões
		int64_t baixado = 0, total = 0;	// em bytes, somando todos os arquivos; total 0 = desconhecido
		int arquivo = 0, arquivos = 0;	// qual está sendo baixado (a partir de 1), de quantos

		// 0 a 100, ou -1 se não dá para saber
		int Porcento() const { return total > 0 ? int(baixado * 100 / total) : -1; }
	};

	// Começa a busca em segundo plano. "pasta" é a do executável, em UTF-8.
	void Iniciar(const std::string& pasta);

	// Espera a busca terminar e devolve a pasta que o jogo deve carregar (UTF-8),
	// ou vazio se não há personagens online. As mensagens saem por "log" e
	// "progresso" é chamado a cada poucos milésimos enquanto espera; ambos na thread
	// que chama. Se "progresso" lançar uma exceção, a busca é cancelada.
	std::string Esperar(const LogFunc& log, const std::function<void(const Andamento&)>& progresso);

	// Acrescenta uma linha ao personagens-online.log depois da busca, para o jogo
	// contar ali o que conseguiu carregar.
	void Registrar(const std::string& texto);
}
