"""Isolated SGSR2 storage experiment. Run in a clean dev15 source checkout.
Linux, GCC, Vulkan headers + ICD, glslc, spirv-val, NumPy. No game inputs.
The script edits only temporary copies and captures output in anonymous RAM.
"""
import os, shlex, subprocess as sp, sys, tempfile, hashlib, json, shutil
from pathlib import Path
import numpy as np

def change(p,a,b):
    s=p.read_text()
    if s.count(a)!=1: raise RuntimeError((str(p),a,s.count(a)))
    p.write_text(s.replace(a,b))

def fixture(p):
    change(p,'s->off+4ull*TS_RING+TD_COUNT*TS_BYTES','s->off+TS_BUFFER+10ull*TS_X*TS_Y*8')
    change(p,'for (unsigned i=1;i<=4;i++) {\n        uint32_t','for (unsigned i=1;i<=5;i++) {\n        uint32_t')
    change(p, '// R=1 G=.5 B=.25, tonemapped by 2.', '// Deterministic moving pattern.')
    change(p,'for (unsigned j=0;j<TS_N;j++) rgb[j]=(15u<<6)|(14u<<17)|(13u<<27);','''for (unsigned j=0;j<TS_N;j++) {
            unsigned x=j%TS_W,y=j/TS_W, b=((x+11*i)/29+y/23)%2;
            rgb[j]=((10u+6*b)<<6 | ((x+i)&63)) |
                (((12u+((y+i)/72)%6)<<6 | ((y+3*i)&63))<<11) |
                (((14u-b)<<5 | ((x+y)&31))<<22);
        }
        pc=tests[(i-1)%3];''')
    change(p,'if (i==3) vkCmdFillBuffer','if (i==4) vkCmdFillBuffer')
    change(p,'assert(ts_dispatch(cb,i,&pc,i==1 || i==4));','''assert(ts_dispatch(cb,i,&pc,i==1 || i==5));
        for(unsigned k=0;k<2;k++) {
            VkBufferImageCopy cp={.bufferOffset=s->off+TS_BUFFER+(2*(i-1)+k)*8ull*TS_X*TS_Y,
                .imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},.imageExtent={TS_X,TS_Y,1}};
            vkCmdCopyImageToBuffer(cb,ts_gpu.images[k?TS_H0+(i&1):TS_OUT].image,
                VK_IMAGE_LAYOUT_GENERAL,s->buf,1,&cp);
        }
        barrier();''')
    change(p,'    tv_dispatch(cb,&tests[ntests-1]); barrier();','''    VkMemoryBarrier visible={K(MEMORY_BARRIER),.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&visible,0,NULL,0,NULL);
    tv_dispatch(cb,&tests[ntests-1]); barrier();''')
    i=p.read_text()
    p.write_text(i[:i.index('    for (unsigned i=1;',i.index('static void sgsr_check'))]+'''    FILE *out=fdopen(atoi(getenv("AB_FD")),"wb"); assert(out);
    assert(fwrite(ts_gpu.store.ptr+TS_BUFFER,8,10*TS_X*TS_Y,out)==10*TS_X*TS_Y);
    assert(fclose(out)==0);
    double t[3]; (void)ts_times(1,t);
'''+i[i.index('    if (ts_gpu.queries) vkDestroyQueryPool'):])

def variant(g,mode):
    h=g/'vka_tdk_sgsr_gpu.inc'
    a=g/'gsr2/gsr2_activate.comp'
    u=g/'gsr2/gsr2_upscale.comp'
    c=g/'gsr2/gsr2_convert.comp'
    if not mode: return
    cond='a==&ts_gpu.images[TS_L0] || a==&ts_gpu.images[TS_L1]'
    if mode==2:cond+=' || a==&ts_gpu.images[TS_YCC]'
    change(h,'.format=VK_FORMAT_R16G16B16A16_SFLOAT,', '.format=('+cond+')?VK_FORMAT_R32_UINT:VK_FORMAT_R16G16B16A16_SFLOAT,')
    change(a,'sampler2D PrevLumaHistory','usampler2D PrevLumaHistory')
    change(a,'binding = 5, rgba16f) uniform writeonly image2D LumaHistory','binding = 5, r32ui) uniform writeonly uimage2D LumaHistory')
    change(a,'texelFetch(PrevLumaHistory, clamp(ib, ivec2(0), ivec2(p.renderSize) - 1), 0).xy','unpackHalf2x16(texelFetch(PrevLumaHistory, clamp(ib, ivec2(0), ivec2(p.renderSize) - 1), 0).x).yx')
    change(a,'imageStore(LumaHistory, ip, vec4(current_luma_diff, 0.0, 0.0));','imageStore(LumaHistory, ip, uvec4(packHalf2x16(current_luma_diff.yx)));')
    if mode!=2:return
    change(c,'binding = 4, rgba16f) uniform writeonly image2D YCoCgColor','binding = 4, r32ui) uniform writeonly uimage2D YCoCgColor')
    change(c,'vec4(Y, Co - 0.5, Cg - 0.5, 0.0)','uvec4((uint(Y*2047.5)<<21u)|(uint(Co*2047.5)<<10u)|uint(Cg*1023.5))')
    for p in (a,u):change(p,'sampler2D YCoCgColor','usampler2D YCoCgColor')
    change(a,'texelFetch(YCoCgColor, ip, 0).x;', 'float(texelFetch(YCoCgColor, ip, 0).x>>21u)*(1.0/2047.5);')
    change(u,'return texelFetch(YCoCgColor, clamp(q, ivec2(0), ivec2(params.renderSize) - 1), 0).xyz;', '''uint s=texelFetch(YCoCgColor, clamp(q, ivec2(0), ivec2(params.renderSize) - 1), 0).x;
    return vec3(float(s>>21u)*(1.0/2047.5),float(s&(2047u<<10u))*4.76953602e-7-0.5,float(s&1023u)*(1.0/1023.5)-0.5);''')

def run(root,mode):
    g=root/'dm/gfx/vk_android'
    test=root/'dm/host/tests/temporal'
    gen=root/'dm/tools/tdk/sgsr_spv.py'
    for path in ('dm/gfx/vk_android/vka_temporal.h','dm/gfx/vk_android/vka_tdk_motion_gpu.inc','dm/gfx/vk_android/tdk_motion_spv.h','dm/gfx/vk_android/tdk_witness.h','dm/gfx/vk_android/vka_tdk_sgsr_gpu.inc','dm/gfx/vk_android/tdk_sgsr_spv.h','dm/tools/tdk/sgsr_spv.py'):
        (root/path).parent.mkdir(parents=True,exist_ok=True)
        shutil.copyfile(path,root/path)
    shutil.copytree('dm/gfx/vk_android/gsr2',g/'gsr2')
    shutil.copytree('dm/host/tests/temporal',test)
    fixture(test/'test_sgsr.inc')
    for src in [test/'camera_motion.comp',*(g/'gsr2').glob('*.comp')]:
        sp.run(['glslc',src,'-o',root/(src.name+'.spv')],check=True)
    variant(g,mode)
    sp.run([sys.executable,gen]+([] if mode else ['--check']),check=True)
    sp.run(shlex.split(os.getenv('CC','gcc'))+['-std=gnu11','-O2','-Wall','-Werror',test/'test.c','-o',root/'ab','-lm','-l:libvulkan.so.1'],check=True)
    fd=os.memfd_create("tdk-test")
    try:
        env=dict(os.environ,AB_FD=str(fd),TD_USE_FIELD="1")
        for name in ("TD_MOTION_MATRICES","TEMPORAL_TEST_OUTPUT","TD_WITNESS"):
            env.pop(name,None)
        sp.run([root/'ab'],cwd=root,env=env,pass_fds=(fd,),stdout=sys.stderr,check=True)
        raw=os.pread(fd,10*1920*1080*8,0)
        assert len(raw)==165888000
        return np.frombuffer(raw,dtype='<f2').reshape(5,2,1080,1920,4)
    finally:os.close(fd)
results={}
for mode in range(3):
    with tempfile.TemporaryDirectory() as d:
        out=run(Path(d).resolve(),mode)
        assert np.isfinite(out).all()
        if not mode: base=out
        item={'sha256':hashlib.sha256(out).hexdigest(),'bytes':out.nbytes}
        for k,name in enumerate(('scene','history')):
            a,b=base[:,k],out[:,k]
            item[name]={'different_bytes':int(np.count_nonzero(a.view('u1')!=b.view('u1'))),
                        'different_pixels':int(np.count_nonzero((a!=b).any(axis=3)))}
            delta=np.abs(a[:,:,:,:3].astype('f')-b[:,:,:,:3])
            item[name].update(mae=float(delta.mean(dtype='d')),peak=float(delta.max()))
        item['history_weight_changes']=int(np.count_nonzero(out[:,0,:,:,3]!=base[:,0,:,:,3]))
        item['active']=[int(np.count_nonzero(t>0)) for t in out[:,0,:,:,3]]
        assert [bool(n) for n in item['active']]==[False,True,True,False,False]
        assert np.all(out[3,0,:,:,3]==-1)
        results[('original','packed_luma','packed_luma_ycocg')[mode]]=item
        print(mode,item,file=sys.stderr)
        del out
print(json.dumps(results,indent=2))
