// Página do raze-duke3d: junta os arquivos, monta o sistema de arquivos que o
// jogo enxerga e liga o que só existe no navegador (mouse, saves, saída).
'use strict';

const $ = (id) => document.getElementById(id);
const canvas = $('canvas');
const PASTA_USUARIO = '/home/web_user/.config/raze';	// raze.ini e saves
let modulo = null;
let jogando = false;

// ---------------------------------------------------------------- mensagens

function avisar(texto, erro = false) {
	$('aviso').textContent = texto;
	$('aviso').classList.toggle('erro', erro);
}

function falhar(texto) {
	jogando = false;
	if (document.pointerLockElement) document.exitPointerLock();
	$('inicio').hidden = false;
	$('barra').hidden = true;
	$('jogar').disabled = false;
	$('jogar').textContent = 'Abrir de novo';
	$('jogar').onclick = () => location.reload();
	avisar(texto, true);
}

// ------------------------------------------ arquivos guardados no navegador

function abrirBanco() {
	return new Promise((ok, erro) => {
		const pedido = indexedDB.open('raze-duke3d-arquivos', 1);
		pedido.onupgradeneeded = () => pedido.result.createObjectStore('arquivos');
		pedido.onsuccess = () => ok(pedido.result);
		pedido.onerror = () => erro(pedido.error);
	});
}

async function banco(modo, acao) {
	const db = await abrirBanco();
	try {
		return await new Promise((ok, erro) => {
			const t = db.transaction('arquivos', modo);
			const pedido = acao(t.objectStore('arquivos'));
			t.oncomplete = () => ok(pedido.result);
			t.onerror = t.onabort = () => erro(t.error);
		});
	} finally {
		db.close();
	}
}

const ler = (chave) => banco('readonly', (a) => a.get(chave));
const guardar = (chave, valor) => banco('readwrite', (a) => a.put(valor, chave));
const esquecer = (chave) => banco('readwrite', (a) => a.delete(chave));

// ------------------------------------------------------- escolha dos arquivos

const mb = (bytes) => (bytes / 1048576).toLocaleString('pt-BR', { maximumFractionDigits: 1 }) + ' MB';
let grp = null;			// { nome, dados: Blob }
let personagens = null;	// [{ caminho, dados: Blob }] da pasta escolhida, ou null para os do site

function mostrarEscolhas() {
	$('grp-estado').textContent = grp ? `${grp.nome}, ${mb(grp.dados.size)}` : 'Escolha o seu DUKE3D.GRP';
	$('grp-botao').textContent = grp ? 'Trocar' : 'Escolher';
	$('pers-estado').textContent = personagens ? `Pasta sua, ${personagens.length} arquivo(s)` : 'Os do site';
	$('pers-site').hidden = !personagens;
	$('jogar').disabled = !grp;
}

async function tentarGuardar(chave, valor) {
	try {
		await guardar(chave, valor);
	} catch (e) {
		avisar('O navegador não deixou guardar o arquivo. Dá para jogar, mas será preciso escolher de novo na próxima vez.');
	}
}

$('grp').onchange = async (ev) => {
	const arquivo = ev.target.files[0];
	ev.target.value = '';
	if (!arquivo) return;
	if (await arquivo.slice(0, 12).text() !== 'KenSilverman') {
		avisar(`${arquivo.name} não é um arquivo GRP do Duke Nukem 3D.`, true);
		return;
	}
	avisar('');
	grp = { nome: arquivo.name, dados: arquivo };
	mostrarEscolhas();
	await tentarGuardar('grp', grp);
};

$('pers').onchange = async (ev) => {
	// O primeiro nível é a própria pasta escolhida.
	const lista = [...ev.target.files].map((f) => ({ caminho: f.webkitRelativePath.split('/').slice(1).join('/'), dados: f }))
		.filter((f) => /\.(def|glb|png|jpe?g)$/i.test(f.caminho));
	ev.target.value = '';
	if (!lista.some((f) => f.caminho.toLowerCase() === 'personagens.def')) {
		avisar('Essa pasta não tem um personagens.def.', true);
		return;
	}
	avisar('');
	personagens = lista;
	mostrarEscolhas();
	await tentarGuardar('personagens', lista);
};

$('pers-site').onclick = async () => {
	personagens = null;
	mostrarEscolhas();
	await esquecer('personagens').catch(() => {});
};

// ---------------------------------------------------------------- downloads

async function baixar(url, progresso) {
	const r = await fetch(url);
	if (!r.ok) throw new Error(`${url}: erro ${r.status}`);
	// Com compressão, content-length é o tamanho comprimido e não serve de total.
	const total = r.headers.get('content-encoding') ? 0 : Number(r.headers.get('content-length'));
	const leitor = r.body.getReader();
	const partes = [];
	let tamanho = 0;
	for (;;) {
		const { done, value } = await leitor.read();
		if (done) break;
		partes.push(value);
		tamanho += value.length;
		if (total && progresso) progresso(Math.min(1, tamanho / total));
	}
	const dados = new Uint8Array(tamanho);
	let pos = 0;
	for (const p of partes) { dados.set(p, pos); pos += p.length; }
	return dados;
}

// Os arquivos citados entre aspas no .def. Caminhos que saem da pasta ficam de fora.
function arquivosCitados(def) {
	const semComentarios = def.replace(/\/\*[\s\S]*?\*\//g, '').replace(/\/\/.*$/gm, '');
	const nomes = [...semComentarios.matchAll(/"([^"\n]+\.(?:glb|png|jpe?g))"/gi)].map((m) => m[1].replace(/\\/g, '/'));
	return [...new Set(nomes)].filter((n) => !n.startsWith('/') && !n.includes(':') && !n.split('/').includes('..'));
}

async function personagensDoSite(progresso) {
	const base = window.CONFIG.personagensUrl;
	if (!base) return [];
	const def = await baixar(base + 'personagens.def');
	const nomes = arquivosCitados(new TextDecoder().decode(def));
	const lista = [];
	for (const nome of nomes) {
		// Um modelo que falta não impede o jogo: aquele personagem continua o original.
		try {
			lista.push({ caminho: nome, dados: await baixar(base + nome.split('/').map(encodeURIComponent).join('/')) });
		} catch (e) {
			console.warn('Personagem não carregado:', e.message);
		}
		progresso((lista.length) / nomes.length);
	}
	// O .def entra por último, quando os arquivos que ele cita já chegaram.
	lista.push({ caminho: 'personagens.def', dados: def });
	return lista;
}

// -------------------------------------------------------------- abrir o jogo

const bytes = async (d) => (d instanceof Uint8Array ? d : new Uint8Array(await d.arrayBuffer()));

function gravar(FS, caminho, dados) {
	FS.mkdirTree(caminho.slice(0, caminho.lastIndexOf('/')) || '/');
	// canOwn: o jogo fica com este vetor, sem fazer outra cópia de dezenas de MB.
	FS.writeFile(caminho, dados, { canOwn: true });
}

const sincronizar = (doNavegador) => new Promise((ok) => {
	modulo.FS.syncfs(doNavegador, (erro) => {
		if (erro) console.warn('Saves e configurações:', erro);
		ok();
	});
});

let salvando = null;
function salvar() {
	if (!jogando || salvando) return;
	modulo._WebSaveConfig();
	salvando = sincronizar(false).finally(() => { salvando = null; });
}

async function jogar() {
	$('jogar').disabled = true;
	$('barra').hidden = false;
	const etapa = (texto) => { avisar(texto); $('barra').value = 0; };
	const barra = (v) => { $('barra').value = v; };
	try {
		etapa('Carregando o jogo');
		modulo = await criarRaze({
			canvas,
			print: (t) => console.log(t),
			printErr: (t) => console.warn(t),
			aoFalhar: falhar,
			aoSair: async (codigo) => {
				jogando = false;
				await sincronizar(false);
				if (codigo !== -1) location.reload();	// -1: falhar() está mostrando o erro
			},
		});
		const { FS } = modulo;
		gravar(FS, '/raze.pk3', await baixar('raze.pk3', barra));
		etapa('Carregando a música');
		gravar(FS, '/soundfonts/raze.sf2', await baixar('raze.sf2', barra));

		etapa('Carregando os personagens');
		let lista = personagens;
		if (!lista) {
			try {
				lista = await personagensDoSite(barra);
			} catch (e) {
				console.warn('Personagens do site:', e.message);
				lista = [];
			}
		}
		for (const p of lista) gravar(FS, '/personagens/' + p.caminho, await bytes(p.dados));

		etapa('Abrindo o jogo');
		FS.mkdirTree(PASTA_USUARIO);
		FS.mount(modulo.IDBFS, {}, PASTA_USUARIO);
		await sincronizar(true);
		gravar(FS, '/DUKE3D.GRP', await bytes(grp.dados));

		// Deixa a mensagem aparecer: a abertura ocupa a página por alguns segundos.
		await new Promise((ok) => requestAnimationFrame(() => setTimeout(ok, 0)));
		jogando = true;
		modulo.callMain(['-iwad', '/DUKE3D.GRP', '+vid_fullscreen', '0', ...window.CONFIG.argumentos]);
		if (!jogando) return;	// falhar() já mostrou o motivo
		$('inicio').hidden = true;
		canvas.focus();
	} catch (e) {
		console.error(e);
		falhar('Não foi possível abrir o jogo: ' + (e.message || e));
	}
}

// --------------------------------------------------- mouse, teclado e saves

// O Esc que solta o mouse não chega ao jogo. Sem isto, o jogador teria que
// apertar duas vezes para abrir o menu.
document.addEventListener('pointerlockchange', () => {
	if (document.pointerLockElement || !jogando || !modulo.querMouse) return;
	for (const tipo of ['keydown', 'keyup']) {
		window.dispatchEvent(new KeyboardEvent(tipo, { key: 'Escape', code: 'Escape', keyCode: 27, which: 27, bubbles: true }));
	}
});

// O navegador só prende o mouse depois de um clique.
canvas.addEventListener('mousedown', () => {
	if (jogando && modulo.querMouse && !document.pointerLockElement) canvas.requestPointerLock();
});
document.addEventListener('mousemove', (ev) => {
	if (!jogando || document.pointerLockElement !== canvas) return;
	modulo.mouseX = (modulo.mouseX || 0) + ev.movementX;
	modulo.mouseY = (modulo.mouseY || 0) + ev.movementY;
});
canvas.addEventListener('contextmenu', (ev) => ev.preventDefault());

document.addEventListener('visibilitychange', () => { if (document.hidden) salvar(); });
window.addEventListener('pagehide', salvar);
setInterval(salvar, 20000);

// Ctrl é o tiro do Duke, e Ctrl+W fecha a aba.
window.addEventListener('beforeunload', (ev) => { if (jogando) ev.preventDefault(); });

// ------------------------------------------------------------------- início

$('jogar').onclick = jogar;

(async () => {
	if (!document.createElement('canvas').getContext('webgl2')) {
		falhar('Este navegador não tem WebGL 2, que o jogo precisa para desenhar.');
		return;
	}
	try {
		grp = await ler('grp') || null;
		personagens = await ler('personagens') || null;
	} catch (e) {
		console.warn('Arquivos guardados:', e);
	}
	mostrarEscolhas();
})();
