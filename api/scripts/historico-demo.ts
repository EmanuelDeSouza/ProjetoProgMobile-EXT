/**
 * DADOS DE DEMONSTRAÇÃO — gera ~30 dias de histórico simulado para a "Casa do SR.JOSÉ",
 * para a apresentação mostrar o sistema como se estivesse em uso desde 30/10/2026.
 * Não roda em produção. Backup antes: docker exec cuidalar-postgres pg_dump -U cuidalar -d cuidalar -Fc > backup.dump
 *
 * Rotina do José Rossato (horário de Brasília, UTC-3):
 *   09:00 acorda · até 12:00 na sala, porta aberta para circular o ar
 *   12:00–14:00 almoço e sesta (sala vazia) · 14:00–18:00 baralho (fora de casa, porta fechada)
 *   18:00–22:30 sala, abajur ao anoitecer · 22:00–22:30 dorme · domingo à tarde fica em casa (visita)
 *
 * Idempotente: apaga o que existir antes de CORTE e gera de novo.
 * Uso: cd api && bun scripts/historico-demo.ts
 */
import postgres from "postgres";

const url = process.env.DATABASE_URL;
if (!url) throw new Error("DATABASE_URL ausente");
const sql = postgres(url);

// Até quando simular. Tudo antes disso (inclusive eventos, alertas e SOS reais de teste) é
// substituído pela simulação. Padrão: agora. Ex.: CORTE=2026-11-28T18:35:00Z bun scripts/historico-demo.ts
const CORTE = process.env.CORTE ? new Date(process.env.CORTE) : new Date();
const INICIO_DIA = { y: 2026, m: 10, d: 30 }; // instalação

// PRNG determinístico (mulberry32)
let s = 20261030;
const rnd = () => {
  s |= 0; s = (s + 0x6d2b79f5) | 0;
  let t = Math.imul(s ^ (s >>> 15), 1 | s);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const entre = (a: number, b: number) => a + rnd() * (b - a);
const inteiro = (a: number, b: number) => Math.floor(entre(a, b + 1));

/** horário local (UTC-3) → Date */
const L = (y: number, m: number, d: number, h: number, mi = 0, se = 0) =>
  new Date(Date.UTC(y, m - 1, d, h + 3, mi, se));
const minutos = (base: Date, min: number) => new Date(base.getTime() + min * 60_000);

type Evento = { dispositivo_id: string; tipo: string; valor: Record<string, unknown>; created_at: string };

async function main() {
  const [res] = await sql<{ id: string }[]>`select id from residencias where nome = 'Casa do SR.JOSÉ'`;
  if (!res) throw new Error("Residência 'Casa do SR.JOSÉ' não encontrada");
  const disps = await sql<{ id: string; tipo: string; nome: string; comodo: string }[]>`
    select id, tipo, nome, comodo from dispositivos where residencia_id = ${res.id}`;
  const por = (tipo: string) => {
    const d = disps.find((x) => x.tipo === tipo);
    if (!d) throw new Error(`dispositivo ${tipo} não encontrado`);
    return d;
  };
  const clima = por("sensor_temperatura"), mov = por("sensor_presenca"), porta = por("sensor_contato");
  const abajur = por("atuador_tomada"), botao = por("botao_sos");
  const [guilherme] = await sql<{ id: string }[]>`select id from usuarios where email = 'cuidador@cuidalar.app'`;
  const [maria] = await sql<{ id: string }[]>`select id from usuarios where email = 'familiar@cuidalar.app'`;
  const [morador] = await sql<{ id: string }[]>`select id from moradores where residencia_id = ${res.id}`;
  if (!guilherme || !morador) throw new Error("usuário ou morador ausente");

  const eventos: Evento[] = [];
  const ev = (d: { id: string }, tipo: string, valor: Record<string, unknown>, t: Date) => {
    if (t < CORTE) eventos.push({ dispositivo_id: d.id, tipo, valor, created_at: t.toISOString() });
  };

  // queda de energia 14/11 03:00–04:50 (sem eventos de nenhum dispositivo)
  const quedaIni = L(2026, 11, 14, 3, 0), quedaFim = L(2026, 11, 14, 4, 50);
  const naQueda = (t: Date) => t >= quedaIni && t < quedaFim;

  const diasQuentes: Record<string, number> = { "2026-11-17": 5.2, "2026-11-24": 5.8, "2026-11-23": 2.5 };

  for (let i = 0; ; i++) {
    const dia = new Date(Date.UTC(INICIO_DIA.y, INICIO_DIA.m - 1, INICIO_DIA.d + i));
    const y = dia.getUTCFullYear(), m = dia.getUTCMonth() + 1, d = dia.getUTCDate();
    if (L(y, m, d, 0) >= CORTE) break;
    const chave = `${y}-${String(m).padStart(2, "0")}-${String(d).padStart(2, "0")}`;
    const domingo = dia.getUTCDay() === 0;
    const primeiroDia = i === 0;

    // ---------- Temperatura e umidade: a cada 15 min ----------
    const media = 23 + i * 0.07 + 1.6 * Math.sin(i / 4.3) + entre(-0.8, 0.8);
    const amp = entre(2.2, 3.6);
    const extra = diasQuentes[chave] ?? 0;
    for (let q = primeiroDia ? 41 : 0; q < 96; q++) {
      const h = q / 4;
      const t = L(y, m, d, 0, q * 15, inteiro(0, 40));
      if (naQueda(t)) continue;
      const pico = Math.exp(-((h - 15.5) ** 2) / 8); // calor extra só à tarde
      const temp = media + amp * Math.sin((2 * Math.PI * (h - 10)) / 24) + extra * pico + entre(-0.2, 0.2);
      const umid = Math.min(88, Math.max(38, 74 - (temp - 20) * 2.6 + entre(-3, 3)));
      ev(clima, "temperatura", { temperatura: Math.round(temp * 10) / 10, umidade: Math.round(umid) }, t);
    }
    if (primeiroDia) continue; // instalado às 10h do dia 30; rotina começa no dia seguinte

    // ---------- Presença na sala ----------
    const acorda = L(y, m, d, 8, inteiro(50, 75)); // 08:50–10:15
    const almoco = L(y, m, d, 12, inteiro(0, 20));
    const sai = domingo ? null : L(y, m, d, 14, inteiro(5, 25));
    const volta = domingo ? null : L(y, m, d, 17, inteiro(50, 75));
    const dorme = L(y, m, d, 22, inteiro(0, 30));
    const blocos: [Date, Date][] = [[minutos(acorda, 8), almoco]];
    if (domingo) blocos.push([L(y, m, d, 14, inteiro(10, 30)), dorme]);
    else blocos.push([minutos(volta!, 2), dorme]);
    for (const [ini, fim] of blocos) {
      let t = minutos(ini, entre(0, 3));
      while (t < fim) {
        if (!naQueda(t)) ev(mov, "presenca", { presenca: true }, t);
        const fica = entre(1.5, 9);
        const f = minutos(t, fica);
        if (!naQueda(f)) ev(mov, "presenca", { presenca: false }, f);
        t = minutos(f, entre(2, 28));
      }
    }
    if (rnd() < 0.35) { // ida ao banheiro de madrugada passando pela sala
      const t = L(y, m, d, inteiro(2, 4), inteiro(0, 59));
      if (!naQueda(t)) { ev(mov, "presenca", { presenca: true }, t); ev(mov, "presenca", { presenca: false }, minutos(t, entre(1, 3))); }
    }

    // ---------- Porta: acorda com ela fechada; às vezes abre um tempo para arejar ----------
    if (rnd() < 0.55) {
      const abre = minutos(acorda, entre(15, 120));
      const fecha = new Date(Math.min(minutos(abre, entre(10, 150)).getTime(), minutos(almoco, -entre(2, 10)).getTime()));
      if (fecha > abre) {
        ev(porta, "contato", { contato: "aberto" }, abre);
        ev(porta, "contato", { contato: "fechado" }, fecha);
      }
    }
    if (domingo) {
      const visita = L(y, m, d, 15, inteiro(0, 30)); // família chega e fica com a porta aberta
      ev(porta, "contato", { contato: "aberto" }, visita);
      ev(porta, "contato", { contato: "fechado" }, L(y, m, d, 18, inteiro(30, 59)));
    } else {
      ev(porta, "contato", { contato: "aberto" }, minutos(sai!, -entre(0.2, 0.8))); // sai
      ev(porta, "contato", { contato: "fechado" }, minutos(sai!, entre(0.1, 0.4)));
      ev(porta, "contato", { contato: "aberto" }, volta!); // chega
      if (chave === "2026-11-09") {
        ev(porta, "contato", { contato: "fechado" }, L(y, m, d, 23, 14)); // esqueceu aberta (alerta)
      } else {
        ev(porta, "contato", { contato: "fechado" }, minutos(volta!, entre(0.2, 1.5)));
        if (rnd() < 0.3) { // às vezes abre um pouco no fim da tarde
          const abre = L(y, m, d, 18, inteiro(20, 59));
          ev(porta, "contato", { contato: "aberto" }, abre);
          ev(porta, "contato", { contato: "fechado" }, minutos(abre, entre(5, 50)));
        }
      }
    }

    // ---------- Abajur: liga ao anoitecer, nem sempre fica ligado até ele dormir ----------
    if (chave === "2026-11-12" || chave === "2026-11-25") {
      ev(abajur, "tomada", { tomada: "ligada" }, L(y, m, d, 19, inteiro(25, 55)));
      ev(abajur, "tomada", { tomada: "desligada" }, L(y, m, d, 22, inteiro(50, 59))); // esqueceu: Guilherme apagou pelo app
    } else if (rnd() < 0.85) {
      const liga = L(y, m, d, 19, inteiro(20, 59));
      ev(abajur, "tomada", { tomada: "ligada" }, liga);
      const sorte = rnd();
      if (sorte < 0.4) { // até dormir
        ev(abajur, "tomada", { tomada: "desligada" }, minutos(dorme, -entre(2, 10)));
      } else if (sorte < 0.75) { // apaga antes (vai ver TV no quarto)
        ev(abajur, "tomada", { tomada: "desligada" }, minutos(liga, entre(40, 130)));
      } else { // apaga e liga de novo mais tarde
        const apaga = minutos(liga, entre(30, 80));
        const religa = minutos(apaga, entre(20, 60));
        ev(abajur, "tomada", { tomada: "desligada" }, apaga);
        if (religa < minutos(dorme, -15)) {
          ev(abajur, "tomada", { tomada: "ligada" }, religa);
          ev(abajur, "tomada", { tomada: "desligada" }, minutos(religa, entre(10, 50)));
        }
      }
    }
  }

  // ---------- Emenda suave com a leitura real atual do DHT22 (últimas 24 h) ----------
  const [atual] = await sql<{ estado_atual: Record<string, unknown> }[]>`select estado_atual from dispositivos where id = ${clima.id}`;
  const real = Number(atual?.estado_atual?.temperatura);
  const temps = eventos.filter((e) => e.tipo === "temperatura");
  const ultimo = temps[temps.length - 1];
  if (ultimo && Number.isFinite(real) && real > 0) {
    const dif = real - Number(ultimo.valor.temperatura);
    const fim = new Date(ultimo.created_at).getTime();
    for (const e of temps) {
      const peso = 1 - (fim - new Date(e.created_at).getTime()) / (24 * 3600_000);
      if (peso <= 0) continue;
      const t = Math.round((Number(e.valor.temperatura) + dif * peso) * 10) / 10;
      const u = Math.min(88, Math.max(38, Math.round(Number(e.valor.umidade) - dif * peso * 2.6)));
      e.valor = { temperatura: t, umidade: u };
    }
  }

  // ---------- SOS (botão físico) ----------
  const sosBotao = L(2026, 11, 20, 19, 41, 12);
  ev(botao, "sos", { emergencia: true }, sosBotao);

  await sql.begin(async (tx) => {
    const ids = disps.map((x) => x.id);
    // limpa histórico simulado anterior e resíduos de teste antigos (antes do CORTE)
    await tx`delete from eventos_dispositivo where dispositivo_id in ${tx(ids)} and created_at < ${CORTE}`;
    await tx`delete from notificacoes where residencia_id = ${res.id} and created_at < ${CORTE}`;
    await tx`delete from alertas where residencia_id = ${res.id} and created_at < ${CORTE}`;
    await tx`delete from sos_eventos where residencia_id = ${res.id} and created_at < ${CORTE}`;

    // datas de cadastro coerentes com 30 dias de uso
    await tx`update residencias set created_at = ${L(2026, 10, 29, 20, 39)} where id = ${res.id}`;
    await tx`update moradores set created_at = ${L(2026, 10, 29, 20, 52)} where id = ${morador.id}`;
    let k = 0;
    for (const dd of [mov, porta, clima, botao, abajur]) {
      await tx`update dispositivos set created_at = ${L(2026, 10, 30, 10, 4 + 3 * k++)} where id = ${dd.id}`;
    }
    const mariaEntra = L(2026, 11, 10, 10, 7);
    if (maria) {
      await tx`update usuarios set created_at = ${mariaEntra} where id = ${maria.id}`;
      await tx`update residencia_membros set created_at = ${mariaEntra} where usuario_id = ${maria.id} and residencia_id = ${res.id}`;
      await tx`update convites set created_at = ${L(2026, 11, 10, 9, 31)} where residencia_id = ${res.id} and email = 'familiar@cuidalar.app'`;
    }

    // eventos em lotes
    for (let i = 0; i < eventos.length; i += 2000) {
      const lote = eventos.slice(i, i + 2000);
      await tx`
        insert into eventos_dispositivo (dispositivo_id, tipo, valor, created_at)
        select * from jsonb_to_recordset(${tx.json(lote)}::jsonb)
          as x(dispositivo_id uuid, tipo text, valor jsonb, created_at timestamptz)`;
    }

    // regras de alerta configuradas na instalação
    await tx`delete from regras_alerta where residencia_id = ${res.id}`;
    const criadaEm = L(2026, 10, 30, 10, 30);
    const [rMov] = await tx<{ id: string }[]>`insert into regras_alerta (residencia_id, dispositivo_id, condicao, parametros, created_at)
      values (${res.id}, ${mov.id}, 'sem_movimento_por', ${tx.json({ horas: 12 })}, ${criadaEm}) returning id`;
    const [rPorta] = await tx<{ id: string }[]>`insert into regras_alerta (residencia_id, dispositivo_id, condicao, parametros, created_at)
      values (${res.id}, ${porta.id}, 'contato_aberto_apos_horario', ${tx.json({ horario: "22:30", horarioFim: "06:00" })}, ${criadaEm}) returning id`;
    const [rTemp] = await tx<{ id: string }[]>`insert into regras_alerta (residencia_id, dispositivo_id, condicao, parametros, created_at)
      values (${res.id}, ${clima.id}, 'temperatura_fora_da_faixa', ${tx.json({ min: 16, max: 30 })}, ${criadaEm}) returning id`;
    void rMov;

    const membrosEm = (t: Date) => [guilherme.id, ...(maria && t >= mariaEntra ? [maria.id] : [])];
    const notificar = async (t: Date, tipo: string, alvo: string, titulo: string, mensagem: string) => {
      for (const u of membrosEm(t)) {
        await tx`insert into notificacoes (usuario_id, residencia_id, tipo, alvo_id, titulo, mensagem, lida_em, created_at)
          values (${u}, ${res.id}, ${tipo}, ${alvo}, ${titulo}, ${mensagem}, ${minutos(t, entre(2, 40))}, ${t})`;
      }
    };
    const alerta = async (o: {
      t: Date; regra: string | null; disp: { id: string }; sev: "baixa" | "media" | "alta";
      quem: string; ackMin: number; nota: string; titulo: string; msg: string;
    }) => {
      const [a] = await tx<{ id: string }[]>`insert into alertas
        (residencia_id, regra_id, dispositivo_id, severidade, status, reconhecido_por, reconhecido_em, nota, created_at)
        values (${res.id}, ${o.regra}, ${o.disp.id}, ${o.sev}, 'reconhecido', ${o.quem}, ${minutos(o.t, o.ackMin)}, ${o.nota}, ${o.t})
        returning id`;
      await notificar(o.t, "alerta", a!.id, o.titulo, o.msg);
    };

    // porta esquecida aberta à noite
    await alerta({ t: L(2026, 11, 9, 22, 31, 5), regra: rPorta!.id, disp: porta, sev: "media", quem: guilherme.id, ackMin: 9,
      nota: "Liguei para ele, tinha esquecido a porta aberta. Já fechou.",
      titulo: "Alerta na residência", msg: `${porta.nome} (${porta.comodo}) está aberta fora do horário.` });
    // queda de energia de madrugada
    for (const dd of [botao, mov]) {
      await alerta({ t: L(2026, 11, 14, 3, 16, dd === botao ? 4 : 9), regra: null, disp: dd, sev: "alta", quem: guilherme.id, ackMin: 284,
        nota: "Faltou luz no bairro de madrugada. Voltou sozinho às 04h50, conferi com ele de manhã.",
        titulo: "⚠️ Dispositivo sem contato", msg: `${dd.nome} (${dd.comodo}) não fala com a gente há mais de 15 minutos.` });
    }
    // calor à tarde (ele estava no baralho)
    const primeiraAcima = (dia: string) =>
      eventos.find((e) => e.tipo === "temperatura" && e.created_at.startsWith(dia) && Number(e.valor.temperatura) > 30)!;
    const q17 = primeiraAcima("2026-11-17"), q24 = primeiraAcima("2026-11-24");
    await alerta({ t: new Date(q17.created_at), regra: rTemp!.id, disp: clima, sev: "baixa", quem: guilherme.id, ackMin: 26,
      nota: "Ele está no baralho, casa fechada. Pedi para abrir as janelas quando voltar.",
      titulo: "Alerta na residência", msg: `${clima.nome} (${clima.comodo}) marcou ${Number(q17.valor.temperatura).toFixed(1)} °C (faixa 16–30 °C).` });
    await alerta({ t: new Date(q24.created_at), regra: rTemp!.id, disp: clima, sev: "baixa", quem: maria!.id, ackMin: 14,
      nota: "Dia muito quente e ele na sesta. Liguei depois e pedi para abrir as janelas antes de sair.",
      titulo: "Alerta na residência", msg: `${clima.nome} (${clima.comodo}) marcou ${Number(q24.valor.temperatura).toFixed(1)} °C (faixa 16–30 °C).` });

    // SOS pelo app, cancelado ("foi sem querer")
    const sosApp = L(2026, 11, 5, 10, 22, 37);
    const [s1] = await tx<{ id: string }[]>`insert into sos_eventos (residencia_id, morador_id, origem, status, created_at)
      values (${res.id}, ${morador.id}, 'app', 'cancelado_pelo_morador', ${sosApp}) returning id`;
    await notificar(sosApp, "sos", s1!.id, "🚨 SOS — pedido de ajuda", "José Rossato pediu ajuda pelo aplicativo. Verifique imediatamente.");
    await notificar(minutos(sosApp, 0.4), "sos_cancelado", s1!.id, "SOS cancelado pelo morador", 'José Rossato cancelou o pedido de ajuda: "foi sem querer".');

    // SOS pelo botão físico, atendido pelo Guilherme
    const [s2] = await tx<{ id: string }[]>`insert into sos_eventos
      (residencia_id, morador_id, dispositivo_id, origem, status, reconhecido_por, reconhecido_em, created_at)
      values (${res.id}, ${morador.id}, ${botao.id}, 'botao_fisico', 'reconhecido', ${guilherme.id}, ${minutos(sosBotao, 3.2)}, ${sosBotao}) returning id`;
    await notificar(sosBotao, "sos", s2!.id, "🚨 SOS — botão de emergência",
      `O botão "${botao.nome}" (${botao.comodo}) foi pressionado. Verifique imediatamente.`);

    // textos de hoje que ainda citam o nome antigo do seed
    await tx`update notificacoes set mensagem = replace(mensagem, 'Dona Elza', 'José Rossato') where residencia_id = ${res.id}`;

    // convite aceito pela Maria
    if (maria) {
      const [c] = await tx<{ id: string }[]>`select id from convites where residencia_id = ${res.id} and email = 'familiar@cuidalar.app'`;
      if (c) await tx`insert into notificacoes (usuario_id, residencia_id, tipo, alvo_id, titulo, mensagem, lida_em, created_at)
        values (${guilherme.id}, ${res.id}, 'convite', ${c.id}, 'Convite aceito', 'Maria Rossato agora acompanha a Casa do SR.JOSÉ.', ${minutos(mariaEntra, 30)}, ${minutos(mariaEntra, 1)})`;
    }
  });

  const porTipo = new Map<string, number>();
  for (const e of eventos) porTipo.set(e.tipo, (porTipo.get(e.tipo) ?? 0) + 1);
  console.log(`✓ ${eventos.length} eventos simulados`, Object.fromEntries(porTipo));
  await sql.end();
}

main().catch(async (e) => {
  console.error(e);
  await sql.end();
  process.exit(1);
});
