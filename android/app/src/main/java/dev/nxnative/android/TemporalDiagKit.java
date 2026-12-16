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
    private static int sent;
    private static boolean active, exporting;
    private static File session;
    private static void show(GameActivity a,String s) {Toast.makeText(a,s,Toast.LENGTH_LONG).show();}
    static void open(GameActivity a,String id) {
        AlertDialog.Builder dialog=new AlertDialog.Builder(a).setTitle("Temporal DiagKit");
        if(active) dialog.setMessage("Captura em andamento. Volte ao jogo e aguarde as quatro fases.");
        else if(exporting) dialog.setMessage("Preparando o ZIP…");
        else {
            dialog.setMessage((sent==0?"Teste SGSR2 em saída privada de 1920×1080. A tela mantém a imagem do jogo. Use o pack atual, escala 1×, painel a 60 Hz e limite de 30 FPS, sem geração de quadros. A carga da GPU aumenta durante o teste. Em jogo, mantenha o HUD visível e siga os quatro avisos até a conclusão.":"Fases solicitadas "+sent+" de 4. Para uma nova sequência, reinicie o jogo.")+
                "\n\nO ZIP inclui vínculos Vulkan, dados do aparelho, hashes e análise dos módulos SPIR-V de base, tempos da GPU quando disponíveis, estatísticas de histórico, amostras esparsas de cor, profundidade e movimento e matrizes candidatas. Sem imagens completas, saves ou memória bruta.");
            if(sent<4) dialog.setPositiveButton(sent==0?"Iniciar SGSR2":"Continuar",(d,w)->start(a,id));
            if(sent>0) dialog.setNeutralButton("Compartilhar ZIP",(d,w)->share(a,id));
        }
        dialog.setNegativeButton("Voltar",null).show();
    }
    private static void start(GameActivity a,String id) {
        if(active || sent>=4) return;
        if(session==null) session=LogProvider.newest(a,id);
        if(session==null || !a.live()) {show(a,"Log ou controle ao vivo indisponível.");return;}
        active=true;
        ui.postDelayed(()->next(a),550);
    }
    private static void next(GameActivity a) {
        if(a.isDestroyed() || a.isFinishing() || !a.hasWindowFocus()) { active=false;return; }
        if(sent==4) { active=false; show(a,"Abra Temporal DiagKit e escolha Compartilhar ZIP."); return; }
        show(a,(sent+1)+"/4 · "+steps[sent]);
        ui.postDelayed(()->{
            if(a.isDestroyed() || !a.hasWindowFocus() || !a.temporalPhase(sent+1)) {
                active=false;
                if(!a.isDestroyed()) show(a,"Captura interrompida. Abra o kit para continuar.");
                return;
            }
            sent++;
            ui.postDelayed(()->awaitPhase(a,sent,0),6500);
        },3500);
    }
    private static void awaitPhase(GameActivity a,int phase,int attempts) {
        if(a.isDestroyed() || a.isFinishing() || !a.hasWindowFocus()) { active=false; return; }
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
                meta.put("sgsr_output","private");
                meta.put("chain",BuildConfig.NX_DMSH_VK_CHAIN); meta.put("scale","1");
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
