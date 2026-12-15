#!/usr/bin/env python3
import os, re, subprocess, sys, json, collections

OBJDIR = sys.argv[1] if len(sys.argv) > 1 else '/tmp/nax-build.9V7Nb8'
objs = sorted(os.path.join(OBJDIR, f) for f in os.listdir(OBJDIR) if f.endswith('.o'))

def run(args):
    return subprocess.run(args, text=True, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, check=True).stdout

sec_re = re.compile(r'^\s*\[\s*(\d+)\]\s+(\S*)\s+(\S+)\s+([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+(\S+)\s+([A-Z]+)\s+(\d+)\s+(\d+)\s+(\d+)\s*$')
sym_re = re.compile(r'^\s*(\d+):\s+([0-9a-fA-F]+)\s+(\d+)\s+(\S+)\s+(\S+)\s+(\S+)\s+(\S+)\s*(.*?)\s*$')
rel_hdr = re.compile(r"^Relocation section '(\.[^']+)' at offset")
rel_re = re.compile(r'^\s*([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+(\S+)\s+([0-9a-fA-F]+)\s+(\S+)(?:\s*([+-])\s*(.*))?\s*$')

objects = []
sections = []
symbols = []
relocs = []
for path in objs:
    obj = os.path.basename(path)
    sh = run(['readelf','-SW',path])
    sec_by_idx = {}
    for line in sh.splitlines():
        m = sec_re.match(line)
        if m:
            idx, name, typ, addr, off, size, es, flg, lk, inf, al = m.groups()
            idx = int(idx)
            sec_by_idx[idx] = {'idx':idx,'name':name,'type':typ,'size':int(size,16),'flags':flg}
    syms = {}
    symtab = run(['readelf','-sW',path])
    for line in symtab.splitlines():
        m = sym_re.match(line)
        if not m:
            continue
        num, value, size, typ, bind, vis, ndx, name = m.groups()
        name = name.strip()
        try:
            ndx_i = int(ndx) if ndx.isdigit() else None
        except ValueError:
            ndx_i = None
        sym = {'num':int(num),'value':int(value,16),'size':int(size),'type':typ,'bind':bind,'ndx':ndx_i,'name':name}
        syms[int(num)] = sym
        symbols.append((obj, sym))
    rel = run(['readelf','-rW',path])
    cur = None
    for line in rel.splitlines():
        h = rel_hdr.match(line)
        if h:
            cur = h.group(1)
            continue
        m = rel_re.match(line)
        if m and cur:
            off, info, typ, sval, sname, sign, add = m.groups()
            addr = int(off,16)
            # symbol name may be followed by a section descriptor for section symbols; ignore those
            apply_sec = cur[5:] if cur.startswith('.rela') else cur
            relocs.append({'obj':obj,'section':apply_sec,'offset':addr,'type':typ,'sym_value':int(sval,16),'sym_name':sname.strip(),'addend':((sign or '+') + (add or ''))})
    objects.append({'obj':obj,'path':path,'sections':sec_by_idx,'symbols':syms})

# global data symbols: defined OBJECT/STT_FUNC in .data-like alloc writable section, excluding metadata sections.
# In compiled Nax module objects, all compiler-generated and source globals live in .data.
globals_by_name = {}
global_rows = []
for o in objects:
    for s in o['symbols'].values():
        if s['type'] != 'OBJECT' or s['ndx'] is None or s['ndx'] == 0:
            continue
        sec = o['sections'].get(s['ndx'])
        if not sec or not sec['name'].startswith('.data'):
            continue
        # metadata sections only exist in custom_links.n.o, not module objects; include module .data
        if sec['name'] in ('.data.rtype','.data.symdef','.data.fndef','.data.caller'):
            continue
        key = s['name']
        g = {'obj':o['obj'],'name':key,'size':s['size'],'value':s['value'],'section':sec['name']}
        global_rows.append(g)
        # names unique across modules; later duplicate names would be merged by linker
        if key in globals_by_name:
            print('WARN duplicate global', key, globals_by_name[key], g, file=sys.stderr)
        globals_by_name[key] = g

# function symbols / closures: FUNC defined in .text or .text.*
funcs = {}
for o in objects:
    for s in o['symbols'].values():
        if s['type'] != 'FUNC' or s['ndx'] is None or s['ndx'] == 0:
            continue
        sec = o['sections'].get(s['ndx'])
        if not sec or not sec['name'].startswith('.text'):
            continue
        # only linker-global function names (exclude .end/.error labels and local)
        if s['bind'] == 'LOCAL' or s['name'].endswith('.end') or s['name'].endswith('.error'):
            continue
        funcs[s['name']] = {'obj':o['obj'],'name':s['name'],'size':sec['size'],'section':sec['name'],'value':s['value'],'bind':s['bind']}

# assign data relocations to containing global
global_edges = collections.defaultdict(list)   # global name -> list of (target, kind)
global_reloc_rows = []
unassigned = []
for r in relocs:
    if not r['section'].startswith('.data') or r['section'] in ('.data.rtype','.data.symdef','.data.fndef','.data.caller'):
        continue
    # find containing global in same object by range
    if r['section'].startswith('.data.global.'):
        # NAX_ELF_GLOBAL_SECTIONS: one section per global, so match by section.
        candidates = [g for g in global_rows if g['obj']==r['obj'] and g['section']==r['section']]
    else:
        candidates = [g for g in global_rows if g['obj']==r['obj'] and g['value'] <= r['offset'] < g['value'] + max(g['size'],1)]
    if not candidates:
        unassigned.append(r)
        continue
    # choose smallest range (nested globals shouldn't happen)
    g = min(candidates, key=lambda x: x['size'])
    target = r['sym_name']
    if target in funcs:
        kind = 'closure'
    elif target in globals_by_name:
        kind = 'global'
    elif target.startswith('rt_') or target in ('main_is_fn','f32_neg_zero_mask','f64_neg_zero_mask'):
        kind = 'metadata'
    else:
        kind = 'other'
    global_edges[g['name']].append((target, kind))
    global_reloc_rows.append({'global':g['name'],'offset':r['offset']-g['value'],'target':target,'kind':kind,'type':r['type']})

# code edges: section -> closure name
section_closure = {}
for f in funcs.values():
    section_closure[f['section']] = f['name']
code_edges = collections.defaultdict(lambda: {'closures':set(),'globals':set(),'other':set()})
for r in relocs:
    if not r['section'].startswith('.text'):
        continue
    sec = r['section']
    owner = section_closure.get(sec)
    if not owner:
        # section may be a local sub-section? map by object+section from symbol table; fallback owner None
        continue
    target = r['sym_name']
    if target in funcs:
        code_edges[owner]['closures'].add(target)
    elif target in globals_by_name and globals_by_name[target]['obj'] == r['obj']:
        code_edges[owner]['globals'].add(target)
    elif target in globals_by_name:
        code_edges[owner]['globals'].add(target)
    else:
        code_edges[owner]['other'].add(target)

# main closure
main_candidates = [n for n in funcs if n == 'main.main' or n.endswith('.main') or n == 'main']
main = 'main.main' if 'main.main' in funcs else (main_candidates[0] if main_candidates else None)
print('objects', len(objs), 'global_data_symbols', len(global_rows), 'unique_global_names', len(globals_by_name), 'closure_symbols', len(funcs), 'main', main)
print('global bytes', sum(g['size'] for g in global_rows))
print('data relocs', len(global_reloc_rows), 'unassigned_data_relocs', len(unassigned))
print('global reloc kinds', collections.Counter(r['kind'] for r in global_reloc_rows))
print('globals with closure relocs', len({e['global'] for e in global_reloc_rows if e['kind']=='closure'}))
print('closure reloc total', sum(1 for e in global_reloc_rows if e['kind']=='closure'))
print('function-valued globals', len({e['global'] for e in global_reloc_rows if e['kind']=='closure'}))
print('vtable globals', len([g for g in global_rows if 'vtable' in g['name']]))
print('vtable with closure relocs', len({e['global'] for e in global_reloc_rows if e['kind']=='closure' and 'vtable' in e['global']}))
print('closure targets unique', len({e['target'] for e in global_reloc_rows if e['kind']=='closure'}))
print('global targets unique', len({e['target'] for e in global_reloc_rows if e['kind']=='global'}))
print('code refs: closures', sum(1 for c in code_edges.values() for _ in c['closures']), 'globals', sum(1 for c in code_edges.values() for _ in c['globals']), 'other', sum(1 for c in code_edges.values() for _ in c['other']))
print('code owners', len(code_edges))
print('main code globals', sorted(code_edges.get(main,{}).get('globals',[]))[:10] if main else [])

# fixed point A: all global closure relocs are roots (Week 5 behavior)
# fixed point B: globals live only from live code or explicit roots; global->global and global->closure edges.
def fixed(global_root_all):
    live_c = set()
    live_g = set()
    qc = collections.deque()
    qg = collections.deque()
    def addc(c):
        if c in funcs and c not in live_c:
            live_c.add(c); qc.append(c)
    def addg(g):
        if g in globals_by_name and g not in live_g:
            live_g.add(g); qg.append(g)
    if main: addc(main)
    if global_root_all:
        for g in globals_by_name:
            addg(g)
    # native roots none measured
    while qc or qg:
        while qc:
            c = qc.popleft()
            e = code_edges.get(c,{})
            for g in e.get('globals',()): addg(g)
            for x in e.get('closures',()): addc(x)
        while qg:
            g = qg.popleft()
            for target,kind in global_edges.get(g,()):
                if kind == 'closure': addc(target)
                elif kind == 'global': addg(target)
    return live_c, live_g

liveA, livegA = fixed(True)
liveB, livegB = fixed(False)
print('fixed all-global-roots: live closures', len(liveA), 'live globals', len(livegA), 'closure text bytes', sum(funcs[c]['size'] for c in liveA))
print('fixed code-rooted:       live closures', len(liveB), 'live globals', len(livegB), 'closure text bytes', sum(funcs[c]['size'] for c in liveB))
print('closures lost by global pruning', len(liveA-liveB), 'text bytes', sum(funcs[c]['size'] for c in liveA-liveB))
print('globals lost by global pruning', len(livegA-livegB), 'bytes', sum(globals_by_name[g]['size'] for g in livegA-livegB))
print('closure symbols unreachable from main even with all globals', len(set(funcs)-liveA))
# closure live only through globals with no live code ref: simulate roots at all globals that are not code-referenced? already B no global roots.
# classify all globals
by = collections.Counter()
for g in globals_by_name:
    has_fn = any(k=='closure' for _,k in global_edges.get(g,()))
    is_v = 'vtable' in g
    if is_v: by['vtable'] += 1
    elif has_fn: by['function-valued non-vtable'] += 1
    else: by['plain data'] += 1
print('global class counts', dict(by))
print('global class bytes', dict(collections.Counter({k:0 for k in by})))
for k in by:
    by[k]=0
for g in globals_by_name.values():
    has_fn = any(k=='closure' for _,k in global_edges.get(g['name'],()))
    is_v = 'vtable' in g['name']
    cls = 'vtable' if is_v else ('function-valued non-vtable' if has_fn else 'plain data')
    by[cls] += g['size']
print('global class bytes', dict(by))

print('VTABLE_CODE_REFS')
for g in sorted(g for g in globals_by_name if 'vtable' in g):
    refs=[c for c,e in code_edges.items() if g in e.get('globals',())]
    print(g, 'code_refs', len(refs), refs[:5], 'targets', [e for e in global_edges.get(g,[])])
print('LIVE_GLOBALS_B', len(livegB), 'bytes', sum(globals_by_name[g]['size'] for g in livegB))
print('DEAD_GLOBALS_B', len(set(globals_by_name)-livegB), 'bytes', sum(globals_by_name[g]['size'] for g in set(globals_by_name)-livegB))
print('LIVE_GLOBALS_A', len(livegA), 'bytes', sum(globals_by_name[g]['size'] for g in livegA))
print('DEAD_GLOBALS_A', len(set(globals_by_name)-livegA), 'bytes', sum(globals_by_name[g]['size'] for g in set(globals_by_name)-livegA))

print('all global closure relocs', sum(1 for g in globals_by_name for _,k in global_edges.get(g,()) if k=='closure'))

# top globals by closure reloc count
top = sorted(((len([1 for _,k in global_edges.get(g,()) if k=='closure']), g, globals_by_name[g]['size']) for g in globals_by_name), reverse=True)[:25]
print('TOP_GLOBALS')
for n,g,sz in top: print(n, g, sz)

# sample vtables
print('SAMPLE_VTABLES')
for g in [g for g in globals_by_name if 'vtable' in g][:20]:
    print(g, globals_by_name[g]['obj'], globals_by_name[g]['size'], global_edges.get(g,[]))

# write json summary
summary = {
 'objects':len(objs),'globals':len(globals_by_name),'global_bytes':sum(g['size'] for g in globals_by_name.values()),
 'closures':len(funcs),'main':main,
 'global_relocs':len(global_reloc_rows),'closure_relocs':sum(1 for r in global_reloc_rows if r['kind']=='closure'),
 'live_all':{'closures':len(liveA),'globals':len(livegA),'text_bytes':sum(funcs[c]['size'] for c in liveA)},
 'live_code':{'closures':len(liveB),'globals':len(livegB),'text_bytes':sum(funcs[c]['size'] for c in liveB)},
 'lost_closures':len(liveA-liveB),'lost_closure_text_bytes':sum(funcs[c]['size'] for c in liveA-liveB),
 'lost_globals':len(livegA-livegB),'lost_global_bytes':sum(globals_by_name[g]['size'] for g in livegA-livegB),
}
with open(os.path.join(os.path.dirname(OBJDIR),'inventory-summary.json'),'w') as f: json.dump(summary,f,indent=2)

# detailed TSV
out = os.path.join(os.path.dirname(OBJDIR),'globals.tsv')
with open(out,'w') as f:
    f.write('obj\tname\tvalue\tsize\tclass\tclosure_relocs\tglobal_relocs\tother_relocs\tclosure_targets\n')
    for g in global_rows:
        edges = global_edges.get(g['name'],[])
        cr=[t for t,k in edges if k=='closure']
        gr=[t for t,k in edges if k=='global']
        ot=[t for t,k in edges if k not in ('closure','global')]
        cls = 'vtable' if 'vtable' in g['name'] else ('function-valued non-vtable' if cr else 'plain data')
        f.write(f"{g['obj']}\t{g['name']}\t{g['value']}\t{g['size']}\t{cls}\t{len(cr)}\t{len(gr)}\t{len(ot)}\t{','.join(cr)}\n")
print('wrote', out)
