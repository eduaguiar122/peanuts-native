"""python3 janelas.py 'log dev14.txt' 'log dev15.txt' > janelas.csv
Recebe um log nxnative completo por arquivo, em UTF-8. Sem bibliotecas externas.
Registros do TDK agrupados pelo quadro de origem, não pela execução diferida.
"""
import csv, re, sys, collections
from pathlib import Path

def process(file):
    pace, cost, event, marks = [], {}, [], []
    for s in Path(file).read_text(encoding='utf8',errors='replace').splitlines():
        m = re.search(r'pace up to frame (\d+) \(([\d.]+) s\).*? ([\d.]+) fps; GPU busy p50/p90 ([\d.]+)/([\d.]+) ms, recording start to GPU end p50/p90 ([\d.]+)/([\d.]+) ms; replay recording ([\d.]+) ms a frame \(its CPU ([\d.]+)\), (\d+) draws;.*?panel ([\d.]+) Hz; thermal (\d+).*?GPU MHz (\d+)/(\d+)',s)
        if m: pace.append(m.groups())
        m = re.search(r"pace cost up to frame (\d+),.*?draws ([\d.]+) \+ texture prepare ([\d.]+).*?slot's GPU work ([\d.]+).*?encoder (?:on a core ([\d.]+)|from the next line).*?barriers [\d.]+ \((\d+)\), copies/clears [\d.]+ \((\d+)\), dispatches [\d.]+ \((\d+)\)",s)
        if m: cost[m[1]]=m.groups()[1:]
        m = re.search(r'tdk: (pose|motion|sgsr|ubo) (.*)',s)
        if m:
            d=dict(re.findall(r'(\w+)=(\S+)',m[2]))
            if 'f' in d: event.append((int(d['f']),m[1],d))
        m=re.search(r'textures re-uploaded after a GPU write into their storage: (\d+)',s)
        if m: marks.append(int(m[1]))
    if not pace: raise ValueError('Nenhuma janela pace reconhecida em '+file)
    prev=0
    for row in pace:
        end=int(row[0])
        if end<=prev: raise ValueError('Mais de uma sessão ou janela repetida')
        c=collections.Counter()
        for f,t,d in event:
            if prev<f<=end:
                if t=='pose':
                    c['poses']+=1
                    c['regions']+=45*int(d['planes'])
                    w,h=map(int,d['rect'].split('x'))
                    if d['motion_status']=='deferred': c['z_bytes']+=4*w*h
                if t=='ubo': c['ubo_events']+=1
                if t=='motion' and int(d['pixels'])>0:
                    c['motion']+=1
                    c['mv_bytes']+=8*int(d['pixels'])
                if t=='sgsr' and d['gate'] in ('ok','validation'):
                    c['sgsr']+=1
                    c['ok']+=int(d['gate']=='ok')
                    c['private_bytes']+=32*1440*810+16*1920*1080
        yield [Path(file).name,prev+1,*row,*cost.get(row[0],['']*7),*(c[k] for k in COUNTS), max(marks,default=0)]
        prev=end

COUNTS='poses regions ubo_events motion sgsr ok z_bytes mv_bytes private_bytes'.split()
if __name__=='__main__':
    if not sys.argv[1:]: sys.exit(__doc__)
    w=csv.writer(sys.stdout,lineterminator='\n')
    w.writerow('log primeiro fim segundos fps gpu50 gpu90 span50 span90 gravacao cpu_replay draws hz termico mhz max_mhz draws_ms textura_ms slot_ms encoder_cpu barreiras copias_limpezas dispatches'.split()+COUNTS+['marco_reenvios_sessao'])
    for file in sys.argv[1:]: w.writerows(process(file))
