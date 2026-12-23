#pragma once

// raze-duke3d: busca os personagens do site quando o jogo abre.
//
// O personagens.def vem de um banco MongoDB e os arquivos que ele cita (.glb e
// texturas) vêm de um bucket S3. O acesso é configurado no arquivo
// personagens-online.ini, ao lado do raze.exe. Sem esse arquivo, nada acontece.
//
// Tudo é gravado em personagens-online/arquivos. Se a rede falhar, o jogo usa a
// última cópia baixada.

#include <atomic>
#include <functional>
#include <string>

namespace PersonagensOnline
{
	enum class Nivel { Info, Aviso, Erro };
	using LogFunc = std::function<void(Nivel, const std::string&)>;

	// Começa a busca em segundo plano. "pasta" é a do executável, em UTF-8.
	void Iniciar(const std::string& pasta);

	// Espera a busca terminar e devolve a pasta que o jogo deve carregar (UTF-8),
	// ou vazio se não há personagens online. As mensagens saem por "log" e
	// "progresso" recebe um texto curto enquanto espera; ambos na thread que chama.
	std::string Esperar(const LogFunc& log, const std::function<void(const std::string&)>& progresso);

	// Acrescenta uma linha ao personagens-online.log depois da busca, para o jogo
	// contar ali o que conseguiu carregar.
	void Registrar(const std::string& texto);
}
