// Configuração da página do jogo. Tudo aqui é público: qualquer visitante
// consegue ler este arquivo. Nunca coloque chaves da AWS nem a URL do MongoDB.
window.CONFIG = {
	// Endereço de onde vêm o personagens.def e os .glb que ele cita, com / no
	// fim. Pode ser outro site, se ele responder com CORS liberado para este.
	// O padrão usa a pasta "personagens" que está ao lado desta página.
	personagensUrl: 'personagens/',

	// Argumentos extras para o jogo, como na linha de comando do raze.exe.
	// Ex.: ['-map', 'e1l1'] já abre na primeira fase.
	argumentos: [],
};
