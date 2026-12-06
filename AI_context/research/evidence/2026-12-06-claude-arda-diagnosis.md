# Diagnóstico do sistema AROS em `arosbox.local` (192.168.166.2)

Encontrei o endpoint pela rede, conectei e usei as 17 ferramentas que ele oferece. Todas são somente leitura e não alterei nada no sistema. Resumo: o sistema está saudável e ocioso. Os problemas reais são o endpoint aberto na rede sem autenticação e um contador da `dos.library` com valor anômalo.

## 1. Como encontrei e me conectei

1. **Rede local:** `ip addr` e `ip route` mostraram, além da `eth0` do WSL, uma interface incomum `aros0` em 192.168.166.1/24. A tabela ARP (`ip neigh`) já tinha um vizinho nela, 192.168.166.2.
2. **Anúncio do serviço:** `avahi-browse -a -r -t` (mDNS/DNS-SD) encontrou o serviço **"AROS ARDA"** do tipo `_agents._tcp`, em `arosbox.local` → `192.168.166.2:8765`. O anúncio diz `proto=mcp`, `path=/mcp`, `proto-ver=2026-07-28`.
3. **Conexão:** usei `curl` com JSON-RPC por HTTP. O servidor segue uma versão do MCP sem sessão, e cheguei à forma correta pelas mensagens de erro dele:
   - `initialize` foi recusado ("not supported; this server implements 2026-07-28");
   - depois ele exigiu o cabeçalho `Mcp-Method`;
   - depois exigiu `params._meta["io.modelcontextprotocol/protocolVersion"]`;
   - com isso, `tools/list` funcionou. Nas chamadas `tools/call` mandei também o cabeçalho `Mcp-Name`.
4. **Servidor:** `arda` v0.1, com 17 ferramentas marcadas como somente leitura (`readOnlyHint`).

**Ferramentas usadas (todas):** `arda_version`, `arda_status`, `arda_sysinfo`, `arda_memory`, `arda_tasks`, `arda_libs`, `arda_devices`, `arda_resources`, `arda_ports`, `arda_semaphores`, `arda_log_status`, `arda_log_read`, `arda_net_status`, `arda_net_interfaces`, `arda_net_routes`, `arda_net_arp`, `arda_net_stats`.

**Comandos do Linux:** `ip`, `avahi-browse`, `curl`, `python3` (para extrair o JSON e converter datas) e `nc`. Uma varredura completa de portas com `nmap` não foi aprovada, então testei só a porta 7777 com `nc`.

## 2. Identificação (observado)

- **Sistema:** AROS 1.12 (versão 41), arquitetura amiga-m68k, exec 51.19, compilado em 5 de dezembro de 2026.
- **CPU:** uma Motorola MC68030. Relógio de quadro de 50 Hz e EClock de 709379 Hz, que são os valores de PAL.
- **Rede:** hostname `arosbox.arosnet`, pilha AROSTCP "Roadshow kernel v0.93", `bsdsocket.library` 5.54, placa `a2065.device` com MAC `00:80:10:98:97:bd`.
- **Agente:** "ARDA/1 agent 0.5", que escuta só em `127.0.0.1:7777`. O programa `C:ardamcp` faz a ponte entre ele e o MCP na porta 8765. Ele tem `CONTROL=0`, ou seja, não aceita comandos de controle.
- **Inferência:** o sistema roda num **emulador UAE** (WinUAE ou FS-UAE), não em hardware real. Os indícios são as tarefas "UAE fs worker", "UAE mouse driver" e "UAE fs automounter" e os dispositivos sem nome cujos ponteiros apontam para a área `0xEFxxxx`, a ROM do UAE.

## 3. Memória (observado)

| Tipo | Total | Livre | Maior bloco livre |
|---|---|---|---|
| Chip | 2,0 MB | 1,93 MB (97%) | 1,93 MB |
| Fast (soma) | 16 MB | 8,0 MB | 7,9 MB |
| Todas | 19,9 MB | 10,4 MB (52%) | 7,9 MB |

- O bloco `expansion.memory` (8 MB, prioridade 40) tem só **88 KB livres**, cerca de 99% ocupado. O bloco "Fast Memory" está praticamente intacto.
- **Inferência:** isso não é falta de memória. O exec usa primeiro o bloco de maior prioridade, e as estruturas do sistema estão nos endereços `0x78…`. As próximas alocações vão para a Fast Memory. A fragmentação está baixa.

## 4. Tarefas (observado)

- São 43 tarefas. Só uma está rodando: a própria thread do agente que atendeu a consulta. Todas as outras estão em espera.
- `CPU_LOAD=0`. Entre duas leituras, com 52 s de intervalo, houve 7459 trocas de tarefa, das quais 4411 foram para o ocioso.
- Nenhuma pilha passa de 25% de uso. A mais alta é a do `timesync`, com 2042 de 8192 bytes.
- Todas as tarefas mostram `CPUTIME=0`. A contagem de CPU por tarefa parece não estar ativa, então não dá para medir o consumo de cada uma.
- Os 6 semáforos públicos estão livres, sem dono e sem ninguém esperando. Não há sinal de travamento entre tarefas.
- Serviços presentes: Wanderer (a área de trabalho), AROSTCP, dhcp, timesync, mdns, AccountsServer, ServicesManager, as pilhas USB Poseidon e Bluetooth, NETTRACE, e ARDA com ardamcp.

## 5. Rede (observado)

- **Interfaces:** `lo0` e `eth0` (192.168.166.2/24).
- **Rotas:** só a rota da rede local. **Não há rota padrão e nenhum servidor DNS** (`DNS_COUNT=0`), mesmo com o processo `dhcp` rodando.
- **Vizinhos:** um único, 192.168.166.1, com MAC `e2:90:2a:98:97:bd`. É exatamente a minha interface `aros0`.
- **Contadores:** nenhum erro de soma de verificação, nenhum pacote descartado, nenhuma retransmissão. Há 6 segmentos TCP duplicados recebidos (`TCP_RCVDUPPACK=6`), o que não preocupa. Houve 20 conexões aceitas, que correspondem às minhas requisições.
- **Porta 7777:** recusa conexão vinda da rede, o que confirma que o agente só ouve localmente.

## 6. Registros (observado)

- O buffer de registros tem capacidade para 1024 entradas e contém só 4, nenhuma sobrescrita. **Não há syslog** (`log.resource` ausente) e as mensagens de depuração do kernel não são capturadas.
- As 4 entradas são do agente: inicialização, escuta em 127.0.0.1:7777 e a conexão de `127.0.0.1:62558`, que é a ponte ardamcp. Não há segredos nem erros.
- O agente tinha cerca de 42 s de uptime no início da análise, ou seja, foi iniciado logo antes.

## 7. Anomalias e riscos

**Riscos de segurança**
1. **Endpoint MCP sem autenticação nem criptografia, anunciado por mDNS.** Observado: qualquer máquina no segmento descobre e consulta o serviço. Ele entrega versões exatas, lista de tarefas, endereços de memória do kernel, a topologia da rede e o conteúdo dos registros. As próprias descrições das ferramentas avisam que os registros podem conter segredos e que as versões indicam "what known flaws may apply". O risco hoje é baixo porque a rede é isolada, mas cresce se a rede for ligada a uma LAN real.
2. **Muitos drivers carregados sem hardware correspondente.** Observado: 119 bibliotecas e 32 dispositivos, incluindo dezenas de classes USB e Bluetooth (rede, serial, FIDO, PAN, HID). Inferência: isso aumenta a superfície de ataque sem benefício neste ambiente emulado.

**Anomalias técnicas**
3. **`dos.library` com open count 53707.** Observado: o valor ficou igual em leituras com cerca de 50 s de intervalo e não aumentou com as minhas requisições. Para comparação, a `utility.library` tem 114. Inferência: algum programa provavelmente vazou aberturas da biblioteca no início, ou o contador está corrompido. É o achado mais estranho. Ele não causa falha agora, mas o contador é de 16 bits e transborda em 65535.
4. **As datas dos registros estão 8 anos atrasadas.** Observado: o buffer marca o horário atual como `NOW=1544084360`. Lido como época Unix, isso dá 2018-12-06. Lido a partir da época Amiga (1978-01-01), dá exatamente 2026-12-06 08:19:20, que bate com `SYSTEM_TIME`. Inferência: o agente usa a época Amiga mas apresenta o valor como Unix. Qualquer ferramenta externa que correlacione esses registros vai errar as datas em 8 anos.
5. **Contadores de rede incoerentes.** Observado: a `eth0` mostra `RXPKT=0` com `RXBYTES=18102`, enquanto a pilha IP registra 190 pacotes entregues. Inferência: o driver `a2065.device` ou a pilha não incrementa o contador de pacotes recebidos.
6. **DHCP ativo, mas sem DNS e sem rota padrão.** Observado. Inferência: o DHCP não obteve resposta, ou a configuração é estática e o dhcp é só residual. Também observado: `timesync` está rodando, mas não tem como chegar a um servidor externo, então o relógio depende do emulador.
7. **Dados de CPU estranhos.** Observado: `CPU_L1_KB=512` e `CPU_MHZ=0`. Inferência: o 68030 tem 256 bytes de cache de instruções mais 256 de dados, então o valor provavelmente está em bytes, rotulado como KB por engano.
8. **Detalhes menores na lista de objetos do sistema.** Observado:
   - `nvdisk.library` 42.0 aparece duas vezes;
   - a porta pública `AROSTCP.diag` não tem tarefa dona;
   - a porta chamada `AROSTCP` pertence à tarefa `NETTRACE`, não à tarefa principal do AROSTCP.

   Inferência: o mais provável é que sejam efeitos de como a pilha é montada. Mesmo assim, uma porta sem dono e outra com o nome da pilha mas pertencente a um processo de rastreamento merecem verificação.

**O que recomendo:** proteger ou desativar o anúncio mDNS e a porta 8765 se a rede for estendida, descobrir quem está abrindo a `dos.library` sem fechar, corrigir a época das datas no agente ARDA e descarregar as classes USB e Bluetooth que não são usadas.

Deixei um script auxiliar em `/tmp/tmp.GlEV92orw4/scripts/mcp.sh`. Ele não chegou a ser executado, porque a execução pedia aprovação, e todas as chamadas foram feitas com `curl` direto.