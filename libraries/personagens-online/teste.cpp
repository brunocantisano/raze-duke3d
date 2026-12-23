// Roda a busca fora do jogo: personagens-online-teste <pasta do ini, com / no fim>
// Usado por teste.py.
#include "personagens_online.h"
#include <cstdio>

int main(int argc, char** argv)
{
	if (argc != 2) return 2;
	PersonagensOnline::Iniciar(argv[1]);
	auto pasta = PersonagensOnline::Esperar(
		[](PersonagensOnline::Nivel, const std::string&) {},
		[](const std::string&) {});
	printf("%s\n", pasta.empty() ? "SEM PERSONAGENS" : "OK");
	return 0;
}
