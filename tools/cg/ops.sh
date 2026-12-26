for n in ${1:-Block BlockTransparent StaticDrawCubes WorldObjectNewLighting LightQuads CloudHD SkyBetter Vignette}; do for w in "" x; do ASAN_OPTIONS=detect_leaks=0 ./run $n $w >/dev/null 2>&1
python3 - <<'E'
for k in 'fv':
    s=open('/tmp/tr2/o.'+k).read()
    i=s.index('inline float vglUnpack'); j=s.index('inline float4x4 vglMul'); s=s[:i]+s[j:]
    s='\n'.join(l for l in s.split('\n') if 'GLFixedToFloat' not in l)
    open('/tmp/tr2/c.'+k,'w').write(s)
E
cgc -profile fp40 c.f > f.asm 2> f.err; cgc -profile vp40 c.v > v.asm 2> v.err; E=$(grep -h "error C" f.err v.err | head -2 | tr '\n' ' '); echo "$n ${w:-old}: 32-bit $(grep -cE '^[A-Z0-9]+R(C|_SAT)? ' f.asm), 16-bit $(grep -cE '^[A-Z0-9]+H(C|_SAT)? ' f.asm), pictures $(grep -c '^TEX' f.asm), corner part $(grep -cE '^[A-Z]+ .*;' v.asm) | $E"; cp f.asm f-$n-${w:-old}.asm; done; done
