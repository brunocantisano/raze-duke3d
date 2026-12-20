// Gera package/personagens/montador.html: uma página só, sem dependências,
// que abre direto do disco (duplo clique) no Chrome ou no Edge.
//   cd tools/montador-personagens && npm install && npm run build
import { build } from 'esbuild';
import { readFileSync, writeFileSync } from 'node:fs';

const result = await build({
	entryPoints: ['src/app.js'],
	bundle: true,
	format: 'iife',
	minify: true,
	write: false,
	target: ['chrome100', 'edge100'],
	legalComments: 'none',
});
const js = result.outputFiles[0].text.replace(/<\/script/gi, '<\\/script');
const html = readFileSync('src/index.html', 'utf8').replace('/*APP*/', () => js);
const out = '../../package/personagens/montador.html';
writeFileSync(out, html);
console.log(`${out}: ${(html.length / 1024).toFixed(0)} KB`);
