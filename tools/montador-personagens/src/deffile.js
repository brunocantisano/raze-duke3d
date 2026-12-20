// Ler e mexer no personagens.def sem estragar o resto do arquivo.
// O bloco de cada personagem gerado pelo montador fica entre as linhas
//   // >>> montador: <nome>      e      // <<< montador: <nome>

const semComentario = (l) => l.replace(/\/\/.*$/, '');
const inicio = (p) => `// >>> montador: ${p.nome}`;
const fim = (p) => `// <<< montador: ${p.nome}`;

// Blocos "model" ativos (não comentados): { ini, fim (linhas), modelo, faixas: [[t0, t1]] }
export function blocosModel(linhas) {
	const res = [];
	for (let i = 0; i < linhas.length; i++) {
		const m = semComentario(linhas[i]).match(/^\s*model\s+"([^"]*)"/);
		if (!m) continue;
		let prof = 0, abriu = false, j = i;
		for (; j < linhas.length; j++) {
			for (const ch of semComentario(linhas[j])) {
				if (ch === '{') { prof++; abriu = true; } else if (ch === '}') prof--;
			}
			if (abriu && prof <= 0) break;
		}
		j = Math.min(j, linhas.length - 1);
		const corpo = linhas.slice(i, j + 1).map(semComentario).join('\n');
		const faixas = [...corpo.matchAll(/tile0\s+(\d+)\s+tile1\s+(\d+)/g)].map((x) => [+x[1], +x[2]]);
		for (const x of corpo.matchAll(/\btile\s+(\d+)/g)) faixas.push([+x[1], +x[1]]);
		res.push({ ini: i, fim: j, modelo: m[1], faixas, corpo });
		i = j;
	}
	return res;
}

const cruza = (b, p) => b.faixas.some(([a, z]) => a <= p.tile1 && z >= p.tile0);

function marcador(linhas, p) {
	const a = linhas.findIndex((l) => l.trim() === inicio(p));
	if (a < 0) return null;
	const b = linhas.findIndex((l, i) => i > a && l.trim() === fim(p));
	return b < 0 ? null : [a, b];
}

// Troca (ou acrescenta) o bloco do personagem p. Blocos antigos ativos que usam os
// mesmos tiles são comentados com //, para não brigarem com o novo.
export function atualizarDef(texto, bloco, p) {
	const eol = texto.includes('\r\n') ? '\r\n' : '\n';
	let linhas = texto.length ? texto.split(/\r?\n/) : [];
	let onde = -1, substituido = false;
	const mk = marcador(linhas, p);
	if (mk) {
		linhas.splice(mk[0], mk[1] - mk[0] + 1);
		onde = mk[0];
		substituido = true;
	}
	const comentados = [];
	for (const b of blocosModel(linhas)) {
		if (!cruza(b, p)) continue;
		comentados.push(b.modelo);
		for (let i = b.ini; i <= b.fim; i++) linhas[i] = '// ' + linhas[i];
	}
	const novas = bloco.split('\n');
	if (onde < 0) {
		while (linhas.length && linhas[linhas.length - 1].trim() === '') linhas.pop();
		if (linhas.length) linhas.push('');
		onde = linhas.length;
	}
	linhas.splice(onde, 0, ...novas);
	let out = linhas.join(eol);
	if (!out.endsWith(eol)) out += eol;
	return { texto: out, substituido, comentados };
}

// Lê as configurações do modelo do personagem p (o bloco do montador, ou o primeiro
// bloco ativo que usa os tiles dele). null se não houver.
export function lerBloco(texto, p) {
	const linhas = texto.split(/\r?\n/);
	const mk = marcador(linhas, p);
	let corpo;
	if (mk) corpo = linhas.slice(mk[0], mk[1] + 1).map(semComentario).join('\n');
	else corpo = blocosModel(linhas).find((b) => cruza(b, p))?.corpo;
	if (!corpo) return null;
	const modelo = corpo.match(/model\s+"([^"]*)"/)?.[1];
	if (!modelo) return null;
	const num = (re) => { const m = corpo.match(re); return m ? parseFloat(m[1]) : undefined; };
	return {
		modelo,
		escala: num(/\bscale\s+([-\d.]+)/),
		zadd: num(/\bzadd\s+([-\d.]+)/),
		padrao: corpo.match(/frame\s*\{[^}]*?name\s+"([^"]*)"/)?.[1],
		acoes: [...corpo.matchAll(/\baction\s+"([^"]+)"\s+"([^"]+)"/g)].map((x) => [x[1], x[2]]),
	};
}
