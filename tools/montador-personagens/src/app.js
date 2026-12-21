// Montador de personagens (raze-duke3d)
// Junta vários FBX (ou GLB) em um .glb só, com uma animação por arquivo, e escreve
// o bloco "model" do personagem no personagens.def.

import * as THREE from 'three';
import { FBXLoader } from 'three/addons/loaders/FBXLoader.js';
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js';
import { GLTFExporter } from 'three/addons/exporters/GLTFExporter.js';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import { PERSONAGENS } from './personagens.js';
import { autoMapear, CLIPE_PARADO } from './mapeamento.js';
import { atualizarDef, lerBloco } from './deffile.js';

const $ = (id) => document.getElementById(id);
const esc = (s) => String(s).replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const semAcento = (s) => s.normalize('NFD').replace(/[\u0300-\u036f]/g, '');
const slug = (s) => semAcento(s).toLowerCase().replace(/\(.*?\)/g, '').replace(/[^a-z0-9]/g, '');

// ---------------------------------------------------------------- estado

let nextId = 1;
const fontes = [];		// { id, arquivo, obj, temMalha, gltf, rest: Map(obj -> [p,q,s]) }
const linhas = [];		// { id, fonte, clip (AnimationClip|null), nome, noLugar }
const imagens = new Map();	// nome do arquivo em minúsculas -> File
const trocas = new Map();	// material.uuid -> THREE.Texture escolhida pelo usuário
let base = null;		// fonte do modelo
let mapa = {};			// ação -> { linha: id|0, umaVez, manual }
let padrao = 0;			// id da linha da animação padrão (0 = nenhuma)
let saidaEditada = false;
// primeira pessoa (só para personagem jogável): animações por id de linha, osso escondido
const maos = { ligado: false, parado: 0, atirando: 0, umaVez: true, osso: '', ossoManual: false, mao: '', maoManual: false };

// ---------------------------------------------------------------- log

function log(msg, cls = '') {
	const d = document.createElement('div');
	d.className = cls;
	d.textContent = msg;
	$('log').prepend(d);
}

// ---------------------------------------------------------------- personagem

for (const [i, p] of PERSONAGENS.entries()) {
	const o = document.createElement('option');
	o.value = i;
	o.textContent = p.nome;
	$('personagem').append(o);
}
$('personagem').value = PERSONAGENS.findIndex((p) => p.nome === 'Lizard Trooper');
const personagem = () => PERSONAGENS[+$('personagem').value];

const faixas = (p) => p.faixas || [[p.tile0, p.tile1]];
const nomeJogavel = () => (personagem().jogavel ? $('nomeJogavel').value.trim().replace(/"/g, '') : '');

// O que o bloco troca: o personagem do jogo, ou um personagem jogável com nome.
// nome: o que vai nas linhas do marcador // >>> montador: <nome>
function alvo() {
	const p = personagem();
	const nj = nomeJogavel();
	return nj ? { ...p, nome: `${p.nome}: ${nj}`, personagem: nj, faixas: faixas(p) } : { ...p, faixas: faixas(p) };
}

function trocarPersonagem() {
	const p = personagem();
	$('tiles').textContent = `tiles ${faixas(p).map(([a, b]) => `${a} a ${b}`).join(' e ')}, ${p.acoes.length} ações`;
	$('jogavel').hidden = !p.jogavel;
	$('secaoMaos').hidden = !p.jogavel;
	if (!saidaEditada) $('saida').value = `${slug(p.nome)}/${slug(p.nome)}.glb`;
	mapa = {};
	for (const [a] of p.acoes) mapa[a] = { linha: 0, umaVez: false, manual: false };
	preencherAuto();
	desenharAcoes();
	desenharBloco();
}
$('personagem').onchange = trocarPersonagem;
$('saida').oninput = () => { saidaEditada = true; desenharBloco(); };
$('escala').oninput = desenharBloco;
$('nomeJogavel').oninput = () => {
	const n = nomeJogavel() || personagem().nome;
	if (!saidaEditada) $('saida').value = `${slug(n)}/${slug(n)}.glb`;
	desenharMaos();
	desenharBloco();
};
$('zadd').oninput = desenharBloco;

// ---------------------------------------------------------------- arquivos

$('drop').onclick = () => $('files').click();
$('drop').onkeydown = (e) => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); $('files').click(); } };
$('files').onchange = () => { adicionarArquivos([...$('files').files]); $('files').value = ''; };
$('drop').ondragover = (e) => { e.preventDefault(); $('drop').classList.add('over'); };
$('drop').ondragleave = () => $('drop').classList.remove('over');
$('drop').ondrop = (e) => {
	e.preventDefault();
	$('drop').classList.remove('over');
	adicionarArquivos([...e.dataTransfer.files]);
};

async function adicionarArquivos(files) {
	// imagens primeiro: os FBX podem apontar para elas
	for (const f of files) if (/\.(png|jpe?g)$/i.test(f.name)) imagens.set(f.name.toLowerCase(), f);
	const imgs = files.filter((f) => /\.(png|jpe?g)$/i.test(f.name));
	if (imgs.length) log(`${imgs.length} imagem(ns) de textura recebida(s): ${imgs.map((f) => f.name).join(', ')}`);
	for (const f of files) {
		if (!/\.(fbx|glb)$/i.test(f.name)) {
			if (!/\.(png|jpe?g)$/i.test(f.name)) log(`${f.name}: ignorado (use .fbx, .glb, .png ou .jpg)`, 'err');
			continue;
		}
		try {
			await carregarFonte(f, f.name);
		} catch (err) {
			console.error(err);
			log(`${f.name}: não consegui ler (${err.message || err})`, 'err');
		}
	}
	preencherAuto();
	desenharTudo();
}

function modificadorURL(url) {
	if (/^(blob|data):/.test(url)) return url;
	const nome = decodeURIComponent(url.split(/[\\/]/).pop()).toLowerCase();
	const semExt = (n) => n.replace(/\.[^.]+$/, '');
	const f = imagens.get(nome) || [...imagens].find(([k]) => semExt(k) === semExt(nome))?.[1];
	if (f) return URL.createObjectURL(f);
	return url;
}

async function carregarFonte(file, nomeArquivo) {
	const buf = await file.arrayBuffer();
	const manager = new THREE.LoadingManager();
	manager.setURLModifier(modificadorURL);
	const faltando = [];
	let pendente = false;
	manager.onStart = () => { pendente = true; };
	manager.onError = (url) => faltando.push(decodeURIComponent(url.split(/[\\/]/).pop()));
	const terminou = new Promise((r) => { manager.onLoad = r; });

	let obj, clips, gltf = false;
	if (/\.glb$/i.test(nomeArquivo)) {
		const res = await new GLTFLoader(manager).parseAsync(buf, '');
		obj = res.scene;
		clips = res.animations;
		gltf = true;
	} else {
		obj = new FBXLoader(manager).parse(buf, '');
		clips = obj.animations || [];
	}
	if (pendente) await Promise.race([terminou, new Promise((r) => setTimeout(r, 10000))]);

	let temMalha = false;
	const rest = new Map();
	obj.traverse((o) => {
		if (o.isMesh) temMalha = true;
		rest.set(o, [o.position.clone(), o.quaternion.clone(), o.scale.clone()]);
	});
	const fonte = { id: nextId++, arquivo: nomeArquivo, obj, temMalha, gltf, rest };
	fontes.push(fonte);

	const validos = clips.filter((c) => c.tracks.length > 0 && c.duration > 0);
	const nomeBase = nomeDoArquivo(nomeArquivo);
	for (const [i, clip] of validos.entries()) {
		let nome = nomeBase;
		// GLB (ou FBX com várias ações do Blender): os clipes já têm nome
		if (validos.length > 1 || gltf) nome = limparNome(clip.name) || `${nomeBase}${i + 1}`;
		linhas.push({ id: nextId++, fonte, clip, nome: nomeUnico(nome), noLugar: false });
	}
	if (!validos.length && !temMalha) {
		fontes.pop();
		throw new Error('sem malha e sem animação');
	}
	if (!validos.length) linhas.push({ id: nextId++, fonte, clip: null, nome: '', noLugar: false });

	let msg = `${nomeArquivo}: ${temMalha ? 'modelo' : 'só esqueleto'}, ${validos.length} animação(ões)`;
	if (faltando.length) msg += `. Texturas não encontradas: ${[...new Set(faltando)].join(', ')} (arraste as imagens junto ou escolha abaixo)`;
	log(msg, faltando.length ? 'err' : '');

	if (temMalha && !base) usarComoBase(fonte);
	return fonte;
}

function limparNome(s) {
	return String(s || '').replace(/["':|]/g, '').replace(/^mixamo\.com$/i, '').trim();
}
function nomeDoArquivo(arquivo) {
	let s = arquivo.replace(/\.[^.]+$/, '').replace(/^mixamo[\s_-]*/i, '');
	s = semAcento(s).split(/[^A-Za-z0-9]+/).filter(Boolean).map((w) => w[0].toUpperCase() + w.slice(1)).join('');
	return s || 'Anim';
}
function nomeUnico(nome, exceto = null) {
	let n = nome, k = 2;
	while (linhas.some((l) => l !== exceto && l.clip && l.nome.toLowerCase() === n.toLowerCase())) n = `${nome}${k++}`;
	return n;
}

// ---------------------------------------------------------------- tabela de animações

function desenharClips() {
	const tb = $('clips').tBodies[0];
	if (!linhas.length) {
		tb.innerHTML = '<tr><td colspan="6" class="hint">Nenhum arquivo ainda.</td></tr>';
		return;
	}
	tb.innerHTML = linhas.map((l) => {
		const f = l.fonte;
		const tag = f === base ? '<span class="tag base">modelo</span>'
			: f.temMalha ? `<button class="icon" data-base="${f.id}" title="Usar a malha deste arquivo">usar como modelo</button>` : '';
		return `<tr data-id="${l.id}" class="${tocando === l.id ? 'sel' : ''}">
			<td>${l.clip ? `<button class="icon" data-play="${l.id}" title="Ver a animação" aria-label="Ver ${esc(l.nome)}">▶</button>` : ''}</td>
			<td>${l.clip ? `<input type="text" data-nome="${l.id}" value="${esc(l.nome)}" aria-label="Nome da animação">` : '<span class="hint">sem animação</span>'}</td>
			<td>${esc(f.arquivo)} ${tag}</td>
			<td>${l.clip ? l.clip.duration.toFixed(2) + ' s' : ''}</td>
			<td>${l.clip ? `<input type="checkbox" data-lugar="${l.id}" ${l.noLugar ? 'checked' : ''} aria-label="No lugar">` : ''}</td>
			<td><button class="icon" data-del="${l.id}" title="Tirar" aria-label="Tirar">✕</button></td></tr>`;
	}).join('');
}

$('clips').addEventListener('click', (e) => {
	const b = e.target.closest('button');
	if (!b) return;
	if (b.dataset.play) tocar(+b.dataset.play);
	if (b.dataset.base) { usarComoBase(fontes.find((f) => f.id === +b.dataset.base)); desenharTudo(); }
	if (b.dataset.del) remover(+b.dataset.del);
});
$('clips').addEventListener('change', (e) => {
	const t = e.target;
	if (t.dataset.nome) {
		const l = linhas.find((x) => x.id === +t.dataset.nome);
		l.nome = nomeUnico(limparNome(t.value) || 'Anim', l);
		t.value = l.nome;
		desenharAcoes();
		desenharBloco();
		if (tocando === l.id) tocar(l.id);
	}
	if (t.dataset.lugar) {
		const l = linhas.find((x) => x.id === +t.dataset.lugar);
		l.noLugar = t.checked;
		if (tocando === l.id) tocar(l.id);
	}
});

function remover(id) {
	const i = linhas.findIndex((l) => l.id === id);
	if (i < 0) return;
	const [l] = linhas.splice(i, 1);
	if (!linhas.some((x) => x.fonte === l.fonte)) {
		fontes.splice(fontes.indexOf(l.fonte), 1);
		if (base === l.fonte) usarComoBase(fontes.find((f) => f.temMalha) || null);
	}
	for (const a in mapa) if (mapa[a].linha === id) mapa[a] = { linha: 0, umaVez: false, manual: false };
	if (padrao === id) padrao = 0;
	if (tocando === id) tocando = 0;
	preencherAuto();
	desenharTudo();
}

// ---------------------------------------------------------------- texturas

function materiaisDaBase() {
	const mats = new Map();
	base?.obj.traverse((o) => {
		if (!o.isMesh) return;
		for (const m of [].concat(o.material)) if (m) mats.set(m.uuid, m);
	});
	return [...mats.values()];
}
function texturaDe(m) {
	const t = trocas.get(m.uuid) || m.map;
	return t && t.image && (t.image.width || t.image.videoWidth) ? t : null;
}
function miniatura(t) {
	try {
		const c = document.createElement('canvas');
		c.width = c.height = 48;
		c.getContext('2d').drawImage(t.image, 0, 0, 48, 48);
		return c.toDataURL();
	} catch { return ''; }
}

function desenharMateriais() {
	const mats = materiaisDaBase();
	if (!mats.length) { $('mats').innerHTML = ''; return; }
	$('mats').innerHTML = `<details ${mats.some((m) => !texturaDe(m)) ? 'open' : ''}><summary>Texturas do modelo (${mats.length} material(is))</summary>` +
		mats.map((m) => {
			const t = texturaDe(m);
			const src = t ? miniatura(t) : '';
			return `<div class="mat">${src ? `<img src="${src}" alt="">` : '<div class="none"></div>'}
				<span>${esc(m.name || 'material')}${t ? '' : ' <span class="hint">sem textura, fica só com a cor</span>'}</span>
				<button data-tex="${m.uuid}">Escolher imagem…</button></div>`;
		}).join('') + '</details>';
}
$('mats').addEventListener('click', (e) => {
	const uuid = e.target.dataset?.tex;
	if (!uuid) return;
	const inp = document.createElement('input');
	inp.type = 'file';
	inp.accept = '.png,.jpg,.jpeg';
	inp.onchange = async () => {
		const f = inp.files[0];
		if (!f) return;
		const tex = await new THREE.TextureLoader().loadAsync(URL.createObjectURL(f));
		tex.colorSpace = THREE.SRGBColorSpace;
		tex.flipY = !base.gltf;
		tex.userData.mimeType = /\.png$/i.test(f.name) ? 'image/png' : 'image/jpeg';
		trocas.set(uuid, tex);
		const m = materiaisDaBase().find((x) => x.uuid === uuid);
		if (m) { m.map = tex; m.needsUpdate = true; if (m.color) m.color.set(0xffffff); }
		desenharMateriais();
	};
	inp.click();
});

// ---------------------------------------------------------------- mapeamento de ações

function preencherAuto() {
	const nomes = linhas.filter((l) => l.clip).map((l) => ({ id: l.id, nome: l.nome }));
	const sug = autoMapear(personagem().acoes.map((a) => a[0]), nomes);
	for (const a in mapa) {
		if (mapa[a].manual) continue;
		mapa[a] = sug[a] ? { linha: sug[a].id, umaVez: sug[a].umaVez, manual: false } : { linha: 0, umaVez: false, manual: false };
	}
	if (!linhas.some((l) => l.id === padrao && l.clip)) {
		const parado = nomes.find((n) => CLIPE_PARADO.test(semAcento(n.nome).toLowerCase()));
		padrao = (parado || nomes[0])?.id || 0;
	}
}

function opcoesClips(sel, vazio) {
	return `<option value="0">${vazio}</option>` + linhas.filter((l) => l.clip)
		.map((l) => `<option value="${l.id}" ${l.id === sel ? 'selected' : ''}>${esc(l.nome)}</option>`).join('');
}

function desenharAcoes() {
	$('padrao').innerHTML = opcoesClips(padrao, 'pose parada (sem animação)');
	$('acoes').tBodies[0].innerHTML = personagem().acoes.map(([a, desc]) => {
		const m = mapa[a];
		return `<tr><td><code>${a}</code></td><td>${esc(desc)}</td>
			<td><select data-acao="${a}" aria-label="Animação de ${a}">${opcoesClips(m.linha, '(padrão)')}</select></td>
			<td><input type="checkbox" data-umavez="${a}" ${m.umaVez ? 'checked' : ''} ${m.linha ? '' : 'disabled'} aria-label="Uma vez"></td></tr>`;
	}).join('');
}
$('padrao').onchange = () => { padrao = +$('padrao').value; desenharBloco(); };
$('acoes').addEventListener('change', (e) => {
	const t = e.target;
	if (t.dataset.acao) {
		const m = mapa[t.dataset.acao];
		m.linha = +t.value;
		m.manual = true;
		if (!m.linha) m.umaVez = false;
		desenharAcoes();
	}
	if (t.dataset.umavez) { mapa[t.dataset.umavez].umaVez = t.checked; mapa[t.dataset.umavez].manual = true; }
	desenharBloco();
	if (t.dataset.acao && +t.value) tocar(+t.value);
});

// ---------------------------------------------------------------- bloco do .def

function nomeDaLinha(id) {
	return linhas.find((l) => l.id === id && l.clip)?.nome || '';
}

// ---------------------------------------------------------------- primeira pessoa

function ossosDaBase() {
	const nomes = [];
	base?.obj.traverse((o) => { if (o.isBone && o.name && !nomes.includes(o.name)) nomes.push(o.name); });
	return nomes;
}

function desenharMaos() {
	const temNome = !!nomeJogavel();
	$('maos').disabled = !temNome;
	$('maos').checked = maos.ligado && temNome;
	$('maosOpcoes').hidden = !$('maos').checked;
	$('maos').parentElement.title = temNome ? '' : 'Dê um nome no menu ao personagem (passo 1) para trocar as mãos.';
	const clips = linhas.filter((l) => l.clip);
	if (!clips.some((l) => l.id === maos.parado)) maos.parado = padrao || clips[0]?.id || 0;
	if (maos.atirando && !clips.some((l) => l.id === maos.atirando)) maos.atirando = 0;
	if (!maos.atirando) maos.atirando = clips.find((l) => /shoot|fire|tiro|atira/i.test(semAcento(l.nome)))?.id || 0;
	$('maosParado').innerHTML = opcoesClips(maos.parado, 'pose parada (sem animação)');
	$('maosAtirando').innerHTML = opcoesClips(maos.atirando, '(igual ao parado)');
	$('maosUmaVez').checked = maos.umaVez;
	const ossos = ossosDaBase();
	if (!maos.ossoManual && !ossos.includes(maos.osso)) maos.osso = ossos.find((n) => /head|cabe/i.test(n)) || '';
	if (!maos.maoManual && !ossos.includes(maos.mao)) maos.mao = ossos.find((n) => /(right|_r\b|\.r\b|direit).*(hand|mao|wrist)|(hand|mao).*(right|_r\b|\.r\b|direit)/i.test(n) && !/thumb|index|middle|ring|pinky|finger/i.test(n)) || '';
	$('maosMao').innerHTML = '<option value="">(nenhuma: os pés vão para a posição)</option>' + ossos
		.map((n) => `<option value="${esc(n)}" ${n === maos.mao ? 'selected' : ''}>${esc(n)}</option>`).join('');
	$('maosOsso').innerHTML = '<option value="">(nenhum)</option>' + ossos
		.map((n) => `<option value="${esc(n)}" ${n === maos.osso ? 'selected' : ''}>${esc(n)}</option>`).join('');
}
$('maos').onchange = () => { maos.ligado = $('maos').checked; desenharMaos(); desenharBloco(); };
$('maosParado').onchange = () => { maos.parado = +$('maosParado').value; desenharBloco(); if (maos.parado) tocar(maos.parado); };
$('maosAtirando').onchange = () => { maos.atirando = +$('maosAtirando').value; desenharBloco(); if (maos.atirando) tocar(maos.atirando); };
$('maosUmaVez').onchange = () => { maos.umaVez = $('maosUmaVez').checked; desenharBloco(); };
$('maosMao').onchange = () => { maos.mao = $('maosMao').value; maos.maoManual = true; desenharBloco(); };
$('maosOsso').onchange = () => { maos.osso = $('maosOsso').value; maos.ossoManual = true; desenharBloco(); };

function textoBloco() {
	const p = personagem();
	const a = alvo();
	const num = (v, d) => { const n = parseFloat(v); return Number.isFinite(n) ? n : d; };
	const escala = num($('escala').value, 1);
	const zadd = num($('zadd').value, 0);
	const out = [
		`// >>> montador: ${a.nome}`,
		'// Gerado pelo montador.html. Para mudar, abra este personagem de novo no montador.',
		`model "${$('saida').value.trim()}"`,
		'{',
		...(a.personagem ? [`    personagem "${a.personagem}"`] : []),
		`    scale ${escala.toFixed(Math.max(1, (String(escala).split('.')[1] || '').length))}`,
	];
	if (zadd) out.push(`    zadd ${zadd}`);
	for (const [t0, t1] of a.faixas) out.push(`    frame { name "${nomeDaLinha(padrao) || 'rest'}" tile0 ${t0} tile1 ${t1} }`);
	const acoes = p.acoes.filter(([a]) => mapa[a]?.linha && nomeDaLinha(mapa[a].linha));
	if (acoes.length) out.push('');
	const larg = Math.max(0, ...acoes.map(([a]) => a.length)) + 2;
	for (const [a] of acoes) {
		const m = mapa[a];
		out.push(`    action ${`"${a}"`.padEnd(larg + 1)} "${nomeDaLinha(m.linha)}${m.umaVez ? ':once' : ''}"`);
	}
	if (a.personagem && maos.ligado) {
		const parado = nomeDaLinha(maos.parado) || 'rest';
		const atirando = nomeDaLinha(maos.atirando);
		out.push('', '    primeirapessoa', '    {');
		if (maos.mao) out.push(`        mao "${maos.mao}"`);
		else out.push('        posicao -3 0 -40', '        altura 48');
		if (maos.osso) out.push(`        esconder "${maos.osso}"`);
		out.push(`        arma "*" "${parado}"${atirando ? ` "${atirando}${maos.umaVez ? ':once' : ''}"` : ''}`, '    }');
	}
	out.push('}', `// <<< montador: ${a.nome}`);
	return out.join('\n');
}

function desenharBloco() {
	$('bloco').textContent = textoBloco();
}

function desenharTudo() {
	desenharClips();
	desenharMateriais();
	desenharAcoes();
	desenharMaos();
	desenharBloco();
	$('salvar').disabled = $('baixar').disabled = !base;
}

// ---------------------------------------------------------------- visualização 3D

const renderer = new THREE.WebGLRenderer({ antialias: true });
renderer.setPixelRatio(Math.min(devicePixelRatio, 2));
renderer.outputColorSpace = THREE.SRGBColorSpace;
$('view').prepend(renderer.domElement);
const cena = new THREE.Scene();
cena.add(new THREE.HemisphereLight(0xffffff, 0x445566, 2.2));
const sol = new THREE.DirectionalLight(0xffffff, 2);
sol.position.set(3, 6, 4);
cena.add(sol);
const grade = new THREE.GridHelper(4, 16, 0x888888, 0x555555);
cena.add(grade);
const camera = new THREE.PerspectiveCamera(40, 1, 0.01, 1000);
camera.position.set(2, 1.6, 3.5);
const controles = new OrbitControls(camera, renderer.domElement);
controles.target.set(0, 0.9, 0);
let mixer = null, tocando = 0;
const relogio = new THREE.Clock();

function redimensionar() {
	const w = $('view').clientWidth, h = $('view').clientHeight;
	renderer.setSize(w, h, false);
	camera.aspect = w / h;
	camera.updateProjectionMatrix();
}
new ResizeObserver(redimensionar).observe($('view'));
renderer.setAnimationLoop(() => {
	mixer?.update(relogio.getDelta());
	controles.update();
	renderer.render(cena, camera);
});

function restaurarPose(fonte) {
	for (const [o, [p, q, s]] of fonte.rest) { o.position.copy(p); o.quaternion.copy(q); o.scale.copy(s); }
}

function usarComoBase(fonte) {
	if (base) { mixer?.stopAllAction(); restaurarPose(base); cena.remove(base.obj); }
	base = fonte;
	mixer = null;
	tocando = 0;
	if (!base) { $('playing').textContent = 'Nenhum modelo'; return; }
	cena.add(base.obj);
	mixer = new THREE.AnimationMixer(base.obj);
	base.obj.updateMatrixWorld(true);
	const caixa = new THREE.Box3().setFromObject(base.obj);
	const tam = caixa.getSize(new THREE.Vector3());
	const centro = caixa.getCenter(new THREE.Vector3());
	const r = Math.max(tam.x, tam.y, tam.z) || 1;
	grade.scale.setScalar(r / 2);
	grade.position.y = caixa.min.y;
	controles.target.copy(centro);
	camera.near = r / 100;
	camera.far = r * 100;
	camera.position.copy(centro).add(new THREE.Vector3(0.6, 0.35, 1).multiplyScalar(r * 1.6));
	camera.updateProjectionMatrix();
	$('playing').textContent = `Modelo: ${base.arquivo} (altura ${tam.y.toFixed(2)})`;
	if (base && Math.max(tam.x, tam.z) > tam.y * 3) log('O modelo parece estar deitado ou muito largo: no jogo ele deve ficar de pé (+Y para cima).', 'err');
}

function tocar(id) {
	const l = linhas.find((x) => x.id === id);
	if (!base || !l?.clip) return;
	mixer.stopAllAction();
	mixer.uncacheRoot(base.obj);
	restaurarPose(base);
	const clip = prepararClip(l);
	mixer.clipAction(clip).play();
	tocando = id;
	$('playing').textContent = `▶ ${l.nome}${l.noLugar ? ' (no lugar)' : ''}`;
	desenharClips();
}

// ---------------------------------------------------------------- clipes: nomes dos ossos e "no lugar"

const normOsso = (n) => n.toLowerCase().replace(/^.*?mixamorig\d*/, '').replace(/[^a-z0-9]/g, '');

function prepararClip(linha) {
	// Animação de outro arquivo: só os ossos. Os nós acima do esqueleto (Armature, grupos)
	// podem ter outra escala ou posição em cada arquivo e estragariam o modelo.
	const soOssos = linha.fonte !== base;
	const nomes = new Set();
	const porNorm = new Map();
	let quadril = null;
	base.obj.traverse((o) => {
		if (!o.name || (soOssos && !o.isBone)) return;
		nomes.add(o.name);
		if (!porNorm.has(normOsso(o.name))) porNorm.set(normOsso(o.name), o.name);
		if (o.isBone && !quadril && /hips|pelvis|quadril/i.test(o.name)) quadril = o;
	});
	if (!quadril) base.obj.traverse((o) => { if (!quadril && o.isBone && !o.parent?.isBone) quadril = o; });

	const tracks = [];
	for (const t of linha.clip.tracks) {
		const pt = THREE.PropertyBinding.parseTrackName(t.name);
		const alvo = nomes.has(pt.nodeName) ? pt.nodeName : porNorm.get(normOsso(pt.nodeName));
		if (!alvo) continue;
		const nt = t.clone();
		nt.name = `${alvo}.${pt.propertyName}${pt.propertyIndex !== undefined ? `[${pt.propertyIndex}]` : ''}`;
		if (linha.noLugar && quadril && alvo === quadril.name && pt.propertyName === 'position') noLugar(nt, quadril);
		tracks.push(nt);
	}
	return new THREE.AnimationClip(linha.nome, linha.clip.duration, tracks);
}

// Mantém só a altura do quadril: tira o deslocamento no chão (horizontal do mundo).
function noLugar(track, osso) {
	const pai = osso.parent;
	pai.updateMatrixWorld(true);
	const cima = new THREE.Vector3(0, 1, 0).transformDirection(pai.matrixWorld.clone().invert()).normalize();
	const v = track.values;
	const v0 = new THREE.Vector3(v[0], v[1], v[2]);
	const p = new THREE.Vector3();
	for (let i = 0; i < v.length; i += 3) {
		p.set(v[i], v[i + 1], v[i + 2]).sub(v0);
		p.copy(cima).multiplyScalar(p.dot(cima)).add(v0);	// só o componente vertical do deslocamento
		v[i] = p.x; v[i + 1] = p.y; v[i + 2] = p.z;
	}
}

// ---------------------------------------------------------------- exportar .glb

async function gerarGLB() {
	if (!base) throw new Error('falta o modelo');
	const clips = linhas.filter((l) => l.clip).map(prepararClip);
	const vazias = clips.filter((c) => !c.tracks.length).map((c) => c.name);
	if (vazias.length) log(`Animações sem nenhum osso em comum com o modelo (ficam paradas): ${vazias.join(', ')}`, 'err');

	mixer.stopAllAction();
	restaurarPose(base);
	base.obj.updateMatrixWorld(true);

	// o exportador do glTF entende melhor material "standard": troca e depois desfaz
	const trocados = [];
	base.obj.traverse((o) => {
		if (!o.isMesh) return;
		const antes = o.material;
		const conv = (m) => {
			const tex = texturaDe(m);
			const n = new THREE.MeshStandardMaterial({
				name: m.name, map: tex, color: tex ? 0xffffff : (m.color || new THREE.Color(0xcccccc)),
				transparent: !!m.transparent, opacity: m.opacity ?? 1, alphaTest: m.alphaTest || 0,
				side: m.side, roughness: 1, metalness: 0,
			});
			return n;
		};
		o.material = Array.isArray(antes) ? antes.map(conv) : conv(antes);
		trocados.push([o, antes]);
	});
	try {
		const glb = await new GLTFExporter().parseAsync(base.obj, { binary: true, animations: clips, onlyVisible: true, maxTextureSize: 2048 });
		return new Uint8Array(glb);
	} finally {
		for (const [o, m] of trocados) o.material = m;
		if (tocando) tocar(tocando);
	}
}

// ---------------------------------------------------------------- salvar

function conferir() {
	const saida = $('saida').value.trim().replace(/\\/g, '/');
	$('saida').value = saida;
	if (!base) { log('Falta o modelo: arraste um FBX com malha.', 'err'); return false; }
	if (!/^[^"]+\.glb$/i.test(saida) || saida.startsWith('/') || saida.includes('..')) { log('O arquivo precisa terminar em .glb e ficar dentro da pasta personagens (ex.: lizard/lizard.glb).', 'err'); return false; }
	return true;
}

async function pastaPersonagens(modo) {
	if (!window.showDirectoryPicker) {
		log('Este navegador não deixa gravar em pastas. Use o Chrome ou o Edge, ou "Só baixar o .glb" e cole o bloco no personagens.def.', 'err');
		return null;
	}
	let dir = await window.showDirectoryPicker({ id: 'personagens', mode: modo });
	if (dir.name.toLowerCase() !== 'personagens') {
		try { dir = await dir.getDirectoryHandle('personagens'); } catch { /* usa a escolhida */ }
	}
	return dir;
}

async function lerTexto(dir, nome) {
	try { return await (await (await dir.getFileHandle(nome)).getFile()).text(); } catch { return null; }
}
async function gravar(dir, caminho, dados) {
	const partes = caminho.split('/');
	const nome = partes.pop();
	for (const p of partes) dir = await dir.getDirectoryHandle(p, { create: true });
	const w = await (await dir.getFileHandle(nome, { create: true })).createWritable();
	await w.write(dados);
	await w.close();
}

$('salvar').onclick = async () => {
	if (!conferir()) return;
	let dir;
	try { dir = await pastaPersonagens('readwrite'); } catch (e) { if (e.name !== 'AbortError') log(e.message, 'err'); return; }
	if (!dir) return;
	try {
		$('salvar').disabled = true;
		log('Gerando o .glb…');
		const glb = await gerarGLB();
		const saida = $('saida').value.trim();
		await gravar(dir, saida, glb);
		log(`${dir.name}/${saida} gravado (${(glb.length / 1024).toFixed(0)} KB).`, 'ok');

		const antigo = await lerTexto(dir, 'personagens.def');
		if (antigo === null) log(`Não achei personagens.def em "${dir.name}": vou criar um. Confira se é a pasta personagens ao lado do raze.exe.`, 'err');
		else await gravar(dir, 'personagens.def.bak', antigo);
		const r = atualizarDef(antigo ?? '', textoBloco(), alvo());
		await gravar(dir, 'personagens.def', r.texto);
		log(`personagens.def ${r.substituido ? 'atualizado (bloco deste personagem trocado)' : 'com o bloco novo no fim'}.`, 'ok');
		for (const c of r.comentados) log(`Bloco antigo de "${c}" usava os mesmos tiles e foi comentado com //.`);
		log('Pronto: abra o jogo (ou digite restart no console) para ver.', 'ok');
	} catch (e) {
		console.error(e);
		log(`Erro ao salvar: ${e.message || e}`, 'err');
	} finally {
		$('salvar').disabled = !base;
	}
};

$('baixar').onclick = async () => {
	if (!conferir()) return;
	try {
		const glb = await gerarGLB();
		const a = document.createElement('a');
		a.href = URL.createObjectURL(new Blob([glb], { type: 'model/gltf-binary' }));
		a.download = $('saida').value.split('/').pop();
		a.click();
		log(`${a.download} baixado (${(glb.length / 1024).toFixed(0)} KB). Coloque em personagens/${$('saida').value} e cole o bloco no personagens.def.`, 'ok');
	} catch (e) {
		console.error(e);
		log(`Erro: ${e.message || e}`, 'err');
	}
};

$('copiar').onclick = async () => {
	try { await navigator.clipboard.writeText(textoBloco()); log('Bloco copiado.', 'ok'); } catch { log('Não consegui copiar: selecione o texto do bloco e use Ctrl+C.', 'err'); }
};

// Abre o que já está no personagens.def para o personagem escolhido: carrega o .glb
// como modelo (com as animações dele) e as ligações das ações.
$('abrir').onclick = async () => {
	let dir;
	try { dir = await pastaPersonagens('read'); } catch (e) { if (e.name !== 'AbortError') log(e.message, 'err'); return; }
	if (!dir) return;
	const def = await lerTexto(dir, 'personagens.def');
	if (def === null) { log(`Não achei personagens.def em "${dir.name}".`, 'err'); return; }
	const p = alvo();
	const b = lerBloco(def, p);
	if (!b) { log(p.personagem ? `O personagens.def não tem o personagem jogável "${p.personagem}". Confira o nome no passo 1.` : `O personagens.def não tem nenhum modelo para ${p.nome} (tiles ${p.tile0}-${p.tile1}). Escolha outro personagem no passo 1.`, 'err'); return; }
	let arq;
	try {
		let d = dir;
		const partes = b.modelo.split('/');
		const nome = partes.pop();
		for (const x of partes) d = await d.getDirectoryHandle(x);
		arq = await (await d.getFileHandle(nome)).getFile();
	} catch { log(`Não achei ${b.modelo} dentro de "${dir.name}".`, 'err'); return; }

	// recomeça do zero com o .glb salvo
	if (base) { mixer?.stopAllAction(); cena.remove(base.obj); }
	base = null; fontes.length = 0; linhas.length = 0; trocas.clear(); tocando = 0;
	try { await carregarFonte(arq, nome(b.modelo)); } catch (e) { log(`${b.modelo}: ${e.message}`, 'err'); return; }
	function nome(c) { return c.split('/').pop(); }

	$('saida').value = b.modelo;
	saidaEditada = true;
	if (b.escala !== undefined) $('escala').value = b.escala;
	$('zadd').value = b.zadd ?? 0;
	const porNome = (n) => linhas.find((l) => l.clip && l.nome.toLowerCase() === n.toLowerCase())?.id || 0;
	padrao = porNome(b.padrao || '');
	for (const a in mapa) mapa[a] = { linha: 0, umaVez: false, manual: true };
	for (const [a, anim] of b.acoes) {
		if (!(a in mapa)) continue;
		const [n, flag] = anim.split(':');
		mapa[a] = { linha: porNome(n), umaVez: /^once$/i.test(flag || ''), manual: true };
	}
	maos.ligado = !!b.maos;
	if (b.maos) {
		const [np, , ] = (b.maos.parado || '').split(':');
		const [na, fa] = (b.maos.atirando || '').split(':');
		maos.parado = porNome(np || '');
		maos.atirando = porNome(na || '');
		maos.umaVez = !b.maos.atirando || /^once$/i.test(fa || '');
		maos.osso = b.maos.osso || '';
		maos.ossoManual = true;
		maos.mao = b.maos.mao || '';
		maos.maoManual = true;
	}
	desenharTudo();
	log(`Aberto: ${b.modelo}, ${linhas.filter((l) => l.clip).length} animação(ões). Arraste mais FBX para acrescentar e salve de novo.`, 'ok');
};

trocarPersonagem();
desenharTudo();
// para testes automáticos
window.__montador = { gerarGLB, textoBloco, linhas, mapa };
