// Sugere qual animação usar em cada ação do jogo pelo nome das animações
// (Mixamo em inglês, ou nomes em português).

const norm = (s) => s.normalize('NFD').replace(/[\u0300-\u036f]/g, '').toLowerCase();

export const CLIPE_PARADO = /idle|parad|stand|breath|respir|espera/;
const ANDAR = /walk|andar|andando|caminh/;
const CORRER = /run|corr|sprint/;
const ATIRAR = /shoot|fir|atir|tiro|attack|ataq|ataca|throw|lanc|arremess/;
const AGACHAR = /crouch|duck|agach|prone|deit|kneel/;
const AGACHADO = '(crouch|duck|agach|prone|deit|kneel)';
const TIRO = '(shoot|fir|atir|tiro)';
const ATIRAR_DE_PE = new RegExp(`^(?!.*${AGACHADO}).*(shoot|fir|atir|tiro|attack|ataq|ataca|throw|lanc|arremess)`);
const AGACHADO_PARADO = new RegExp(`^(?!.*(${TIRO}|walk|andar|run|corr)).*${AGACHADO}`);
const MORRER = /death|dead|die|dying|morr|morte/;
const DANO = /hit|react|flinch|dano|impact|pain/;

// [fim do nome da ação, [padrões dos nomes de animação, em ordem de preferência], toca uma vez]
const REGRAS = [
	[/(DUCKSHOOT|DIVESHOOT)$/, [new RegExp(`${AGACHADO}.*${TIRO}|${TIRO}.*${AGACHADO}`), ATIRAR]],
	[/RUNBACK$/, [/(run|corr).*(back|tras|costas)|(back|tras|costas).*(run|corr)/, /back|tras|costas/]],
	[/(WALKINGBACK|WALKBACK)$/, [/back|tras|costas/]],
	[/(DEAD|PLAYDEAD|EXPLODEAD|SUFFERDEAD)$/, [MORRER], true],
	[/(DYING|DESTRUCT|EXPLODE)$/, [MORRER], true],
	[/(ABOUTTOSHOOT|COCK)$/, [/aim|mira|cock|engatilh/]],
	[/(SHOOT|SHOOTING|LOB|LOBBING|ATACK)$/, [ATIRAR_DE_PE, ATIRAR]],
	[/(FLINTCH|JETPACKILL|SUFFERING)$/, [DANO]],
	[/HIT$/, [/punch|golpe|melee|soco|hit/]],
	[/(JUMP|JUMPING)$/, [/jump|pul/]],
	[/(FALL|FALLING)$/, [/fall|cai|queda/]],
	[/SCREAM$/, [/scream|roar|grit|yell|taunt|urr/]],
	[/CRAWLING$/, [/crawl|rasteja/, AGACHADO_PARADO, AGACHAR]],
	[/(DUCK|DUCKING|DIVE)$/, [AGACHADO_PARADO, AGACHAR, /dive|mergulh/]],
	[/(ABOUTHIDE|HIDE)$/, [/hide|escond/, AGACHADO_PARADO, AGACHAR]],
	[/REAPPEAR$/, [/appear|stand ?up|get ?up|levant/]],
	[/THROWNBACK$/, [/knock|thrown|fly ?back|arremessad/, DANO]],
	[/(JETPACK|JPHOUVER)$/, [/fly|jetpack|voo|voa|hover/]],
	[/(SWIM|CRUZING)/, [/swim|nad/]],
	[/TREDWATER$/, [/tread|swim|nad|boia/]],
	[/KICK/, [/kick|chut/]],
	[/SCRATCH/, [/scratch|coc/]],
	[/SPIN$/, [/spin|gir|turn/]],
	[/LAYIT$/, [/lay|bota|ovo|egg/]],
	[/THINK$/, [/think|pens|look|olh/]],
	[/(STAND|BREETH|WAIT|SWIMMINGWAIT)$/, [CLIPE_PARADO]],
];

// acoes: nomes das ações do personagem; clipes: [{ id, nome }]
// Devolve { AÇÃO: { id, umaVez } } só para as ações que acharam animação.
export function autoMapear(acoes, clipes) {
	const lista = clipes.map((c) => ({ ...c, n: norm(c.nome) }));
	const achar = (...pads) => {
		for (const p of pads) {
			const c = lista.find((x) => p.test(x.n));
			if (c) return c;
		}
		return null;
	};
	const res = {};
	for (const a of acoes) {
		let c = null, umaVez = false;
		// andar e correr (menos de costas): um serve de reserva para o outro
		if (/(RUN|RUNNING|GET|FLEE)$/.test(a) && !/BACK$/.test(a)) c = achar(CORRER, ANDAR);
		else if (/(WALKING|WALK)$/.test(a) && !/BACK$/.test(a)) c = achar(ANDAR, CORRER);
		else {
			for (const [r, pads, once] of REGRAS) {
				if (!r.test(a)) continue;
				c = achar(...pads);
				umaVez = !!once;
				break;
			}
		}
		if (c) res[a] = { id: c.id, umaVez };
	}
	return res;
}
