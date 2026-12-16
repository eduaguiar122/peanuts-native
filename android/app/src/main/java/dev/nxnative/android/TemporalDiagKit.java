package dev.nxnative.android;

import android.app.AlertDialog;
import android.content.ClipData;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.widget.Toast;
import java.io.File;
import java.util.LinkedHashMap;
import java.util.Map;

final class TemporalDiagKit {
    private static final Handler ui=new Handler(Looper.getMainLooper());
    private static final String[] steps={"Câmera parada","Gire a câmera devagar, também na vertical","Mova o personagem com a câmera fixa","Combate com HUD"};
    private static int sent, awaited;   // phases requested; phases whose wait for the log ended
    private static boolean active, exporting, motionOnly;
    private static File session;
    private static void show(GameActivity a,String s) {Toast.makeText(a,s,Toast.LENGTH_LONG).show();}
    // C replaces the 1440×810 → 1920×1080 pass that only this Resolution scale creates; at any other
    // scale every frame stops at the reader gate and no SGSR2 output is produced.
    private static final String SCALE="810p-1080p";
    private static String scaleName(String v) {return v.startsWith("810p-")?v.replace("-"," → "):v+"x";}
    static void open(GameActivity a,String id) {
        // A dialog takes the window focus, and the next focus check would interrupt the run it asks to wait for.
        if(active) { show(a,"Captura em andamento · "+sent+" de 4 fases solicitadas. Volte ao jogo."); return; }
        AlertDialog.Builder dialog=new AlertDialog.Builder(a).setTitle("Temporal DiagKit");
        if(exporting) dialog.setMessage("Preparando o ZIP…");
        else {
            if(sent==0) {
                dialog.setMessage("A · Referência — jogue 15 s antes de iniciar. Mantenha 810p → 1080p, 30 FPS, painel a 60 Hz e geração de quadros desligada. Escala desta execução: "+scaleName(a.runScale())+".\n\nB · Movimento — coleta sem reconstrução.\nC · SGSR2 — mesma coleta e teste em saída privada. A tela mantém a imagem do jogo.\n\nEscolha um modo por execução. Siga os quatro avisos com o HUD visível. O ZIP contém dados do aparelho, matrizes, amostras e tempos. Guarde também o log.");
                dialog.setNeutralButton("B · Movimento",(d,w)->start(a,id,true));
                dialog.setPositiveButton("C · SGSR2",(d,w)->start(a,id,false));
            } else {
                dialog.setMessage((motionOnly?"B · Movimento":"C · SGSR2")+" · Fases solicitadas "+sent+" de 4. Para trocar de modo, encerre e abra o jogo.");
                if(sent<4 || sent>awaited) dialog.setPositiveButton("Continuar",(d,w)->start(a,id,motionOnly));
                dialog.setNeutralButton("Compartilhar ZIP",(d,w)->share(a,id));
            }
        }
        dialog.setNegativeButton("Voltar",null).show();
    }
    private static void start(GameActivity a,String id,boolean control) {
        if(active || (sent>=4 && awaited>=4)) return;
        if(!control && !SCALE.equals(a.runScale())) {
            show(a,"C · SGSR2 exige Escala de resolução 810p → 1080p. Esta execução está em "+scaleName(a.runScale())+". Ajuste em Imagem e reinicie o jogo.");
            return;
        }
        if(session==null) session=LogProvider.newest(a,id);
        if(session==null || !a.live()) {show(a,"Log ou controle ao vivo indisponível.");return;}
        motionOnly=control;
        active=true;
        // A run interrupted while its last phase was still awaited waits for it before asking for the next one.
        ui.postDelayed(()->{ if(sent>awaited) awaitPhase(a,sent,0); else next(a); },550);
    }
    private static void interrupted(GameActivity a) {
        active=false;
        if(!a.isDestroyed()) show(a,"Captura interrompida. Abra o kit para continuar.");
    }
    private static void next(GameActivity a) {
        if(a.isDestroyed() || a.isFinishing() || !a.hasWindowFocus()) { interrupted(a); return; }
        if(sent==4) { active=false; show(a,"Abra Temporal DiagKit e escolha Compartilhar ZIP."); return; }
        show(a,(sent+1)+"/4 · "+steps[sent]);
        ui.postDelayed(()->{
            if(a.isDestroyed() || !a.hasWindowFocus() || !a.temporalPhase(sent+1,motionOnly)) { interrupted(a); return; }
            sent++;
            ui.postDelayed(()->awaitPhase(a,sent,0),6500);
        },3500);
    }
    private static void awaitPhase(GameActivity a,int phase,int attempts) {
        if(a.isDestroyed() || a.isFinishing() || !a.hasWindowFocus()) { interrupted(a); return; }
        File log=session;
        new Thread(()->{
            boolean ready=false;
            try { ready=TemporalArchive.settled(log,phase); } catch(java.io.IOException ignored) {}
            boolean done=ready;
            ui.post(()->{
                if(!active || phase!=sent) return;
                if(!done && attempts<16) {
                    ui.postDelayed(()->awaitPhase(a,phase,attempts+1),1000);
                    return;
                }
                awaited=phase;
                if(!done && !a.isDestroyed()) show(a,"Fase "+phase+" sem confirmação completa. Guarde o ZIP.");
                ui.postDelayed(()->next(a),done?0:3500);
            });
        },"tdk-progress").start();
    }
    private static void share(GameActivity a,String id) {
        if(session==null || exporting || active) return;
        exporting=true;
        new Thread(()->{
            try {
                File file=new File(LogProvider.dir(a),"TDK-"+id+"-"+System.currentTimeMillis()+".zip");
                Map<String,String> meta=new LinkedHashMap<>();
                meta.put("title_id",id); meta.put("device",Build.MODEL); meta.put("api",Integer.toString(Build.VERSION.SDK_INT));
                meta.put("app",BuildConfig.VERSION_NAME); meta.put("commit",BuildConfig.NX_COMMIT);
                meta.put("test_mode",motionOnly?"motion":"sgsr");
                if(!motionOnly) meta.put("sgsr_output","private");
                meta.put("target_panel_hz","60");
                meta.put("target_render_fps","30");
                meta.put("chain",BuildConfig.NX_DMSH_VK_CHAIN); meta.put("scale",a.runScale());
                String status=TemporalArchive.write(session,file,meta);
                ui.post(()->{
                    exporting=false;
                    if(a.isDestroyed() || a.isFinishing()) return;
                    show(a,status);
                    Uri uri=LogProvider.uri(file);
                    Intent send=new Intent(Intent.ACTION_SEND).setType("application/zip").putExtra(Intent.EXTRA_STREAM,uri)
                        .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                    send.setClipData(ClipData.newRawUri(file.getName(),uri));
                    a.startActivity(Intent.createChooser(send,"Temporal DiagKit"));
                });
            } catch(Exception e) {
                ui.post(()->{exporting=false; if(!a.isDestroyed()) show(a,"Falha na exportação. Use Share log.");});
            }
        },"tdk-export").start();
    }
}
