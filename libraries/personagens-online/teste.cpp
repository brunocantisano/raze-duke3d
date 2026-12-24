// Roda a busca fora do jogo: personagens-online-teste <pasta do ini, com / no fim>
// Usado por teste.py.
#include "personagens_online.h"
#include <cstdio>
#include <filesystem>

// No Windows os argumentos só chegam sem perda em UTF-16.
#ifdef _WIN32
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
{
	if (argc != 2) return 2;
	PersonagensOnline::Iniciar(std::filesystem::path(argv[1]).u8string());
	int ultimo = -1;
	auto pasta = PersonagensOnline::Esperar(
		[](PersonagensOnline::Nivel, const std::string&) {},
		[&](const PersonagensOnline::Andamento& a)
		{
			if (a.Porcento() == ultimo || !a.baixando) return;
			if (a.Porcento() < ultimo || a.Porcento() > 100) printf("PORCENTAGEM ERRADA %d\n", a.Porcento());
			ultimo = a.Porcento();
			fprintf(stderr, "%d%%\n", ultimo);
		});
	printf("%s\n", pasta.empty() ? "SEM PERSONAGENS" : "OK");
	return 0;
}
