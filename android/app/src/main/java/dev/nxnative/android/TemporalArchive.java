package dev.nxnative.android;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.*;
import java.util.regex.*;
import java.util.zip.*;

// Pure Java. Build a filtered DiagKit v1 session from a single live run log.
// Keep identifiers and derived numbers only. Never include unrelated log lines.
final class TemporalArchive {
    private static final int LIMIT=64*1024*1024, MAX_LINES=32000;
    private static final Pattern EVENT=Pattern.compile("^.*?\\[vk] tdk: ([a-z_]+) ([a-zA-Z0-9_.,=+ /-]+)$");
    private static final Pattern PAIR=Pattern.compile("([A-Za-z0-9_]+)=([A-Za-z0-9_.,+/-]+)");
    // Poll on a worker only. A final motion event can trail the last frame
    // because both the descriptor snapshot and the compute dispatch need fences.
    static boolean settled(File log,int phase) throws IOException {
        try(RandomAccessFile in=new RandomAccessFile(log,"r")) {
            long end=in.length();
            int n=(int)Math.min(end,4L*1024*1024);
            in.seek(end-n);
            byte[] buf=new byte[n];
            in.readFully(buf);
            String tail=new String(buf,StandardCharsets.ISO_8859_1);
            String key=" phase="+phase+" f=";
            int frames=0, poses=0, motion=0, sgsr=0;
            boolean expected=false;
            for(int start=0,stop; start<n; start=stop+1) {
                int tag=tail.indexOf("[vk] tdk: ",start);
                if(tag<0) break;
                stop=tail.indexOf('\n',tag);
                if(stop<0) break;
                String line=tail.substring(tag,stop);
                if(!line.contains(key)) continue;
                if(line.startsWith("[vk] tdk: frame ")) frames++;
                if(line.startsWith("[vk] tdk: pose ")) poses++;
                if(line.startsWith("[vk] tdk: begin ") && line.contains(" sgsr=1")) expected=true;
                if(line.startsWith("[vk] tdk: sgsr ")) sgsr++;
                if(line.startsWith("[vk] tdk: motion ")) motion++;
            }
            return frames==65 && poses==64 && motion==63 && (!expected || sgsr==63);
        }
    }

    static String quote(String value) {
        StringBuilder out=new StringBuilder("\"");
        for(int i=0;i<value.length();i++) {
            char c=value.charAt(i);
            if(c=='"' || c=='\\') out.append('\\');
            out.append(c<32?' ':c);
        }
        return out.append('"').toString();
    }
    static String hex(byte[] bytes) {
        StringBuilder out=new StringBuilder();
        for(byte b:bytes) out.append(String.format(Locale.ROOT,"%02x",b&255));
        return out.toString();
    }
    private static String object(Map<String,String> fields) {
        StringJoiner o=new StringJoiner(",","{","}");
        for(Map.Entry<String,String> kv:fields.entrySet()) o.add(quote(kv.getKey())+":"+quote(kv.getValue()));
        return o.toString();
    }
    private static long number(Map<String,String> data,String key) {
        try { return Long.parseLong(data.get(key)); } catch(NumberFormatException e) {return 0;}
    }
    private static void put(ZipOutputStream out,String name,String text) throws IOException {
        out.putNextEntry(new ZipEntry(name));
        out.write(text.getBytes(StandardCharsets.UTF_8));
        out.closeEntry();
    }
    static String write(File source, File target, Map<String,String> meta) throws Exception {
        long wall=System.currentTimeMillis()*1000000L, mono=System.nanoTime();
        MessageDigest sha=MessageDigest.getInstance("SHA-256");
        Map<String,Integer> counters=new TreeMap<>();
        int[] frames=new int[5], poses=new int[5];
        int[] captured=new int[5];
        int sgsr=0, accumulated=0;
        int colors=0, spans=0, records=0, bad=0, fieldsOk=0, witnessRows=0, expectedRows=0; boolean capped=false;
        StringBuilder trace=new StringBuilder("{\"traceEvents\":[");
        File tmp=File.createTempFile("tdk-",".part",target.getParentFile());
        try {
            try(ZipOutputStream out=new ZipOutputStream(new BufferedOutputStream(new FileOutputStream(tmp)));
                BufferedReader in=new BufferedReader(new InputStreamReader(new FileInputStream(source),StandardCharsets.UTF_8))) {
                out.putNextEntry(new ZipEntry("logs.jsonl"));
                int bytes=0;
                for(String line;(line=in.readLine())!=null;) {
                    if(line.startsWith("[nxlaunch] env PN_BUILD_ID=")) {
                        String id=line.substring(line.indexOf('=')+1);
                        if(id.matches("[0-9a-fA-F]{16,64}")) meta.put("game_build",id);
                    }
                    if(line.startsWith("[nxlaunch] GPU driver: ")) meta.put("gpu_driver",line.substring(23).split(" /| \\(/",2)[0]);
                    if(line.startsWith("[nxlaunch] env DM_RES_SCALE=")) meta.put("scale",line.substring(line.indexOf('=')+1));
                    if(!line.contains("[vk] tdk: ")) continue;
                    Matcher m=EVENT.matcher(line);
                    if(!m.matches() || line.length()>4096) { bad++; continue; }
                    String kind=m.group(1);
                    Map<String,String> fields=new LinkedHashMap<>();
                    Matcher f=PAIR.matcher(m.group(2));
                    while(f.find()) fields.put(f.group(1),f.group(2));
                    long ns=number(fields,"ns");
                    int phase=(int)number(fields,"phase");
                    if(ns<=0 || phase<1 || phase>4 || !fields.containsKey("f")) {bad++;continue;}
                    long tid=number(fields,"tid");
                    String row="{\"schema_version\":1,\"sequence\":"+(records+1)+",\"timestamp_unix_ns\":"+(wall+ns-mono)+
                        ",\"timestamp_steady_ns\":"+ns+",\"thread_id\":"+tid+",\"level\":\"INFO\",\"message\":\""+kind+
                        "\",\"fields\":"+object(fields)+"}\n";
                    byte[] data=row.getBytes(StandardCharsets.UTF_8);
                    if(records>=MAX_LINES || bytes+data.length>LIMIT-1024*1024) { capped=true; break; }
                    bytes+=data.length; records++; out.write(data); sha.update(data);
                    counters.merge(kind,1,Integer::sum);
                    if(kind.equals("pose") && "1".equals(fields.get("consensus"))) poses[phase]++;
                    if(kind.equals("sgsr") && "ok".equals(fields.get("gate"))) {
                        sgsr++;
                        if(number(fields,"used")>0) accumulated++;
                    }
                    if(kind.equals("motion") && "ok".equals(fields.get("gate"))) {
                        fieldsOk++;
                        long count=number(fields,"rows");
                        if(count<1 || count>7) bad++;
                        else expectedRows+=(int)count;
                    }
                    if(kind.equals("depth_span") && "ok".equals(fields.get("gate"))) spans++;
                    if(kind.equals("color") && fields.getOrDefault("rgb","").length()==270) colors++;
                    if(kind.equals("witness")) witnessRows++;
                    if(kind.equals("frame") && "recorded".equals(fields.get("status"))) captured[phase]++;
                    if(kind.equals("frame")) {
                        frames[phase]++;
                        long us=number(fields,"elapsed_ns")/1000;
                        if(trace.charAt(trace.length()-1)!='[') trace.append(',');
                        trace.append("{\"name\":\"Replay interval ").append(phase)
                            .append("\",\"cat\":\"temporal\",\"ph\":\"X\",\"pid\":1,\"tid\":").append(tid)
                            .append(",\"ts\":").append(ns/1000-us).append(",\"dur\":").append(us).append('}');
                    }
                }
                out.closeEntry();
                if(records==0) throw new IOException("Nenhum evento do renderizador. Use Compartilhar log.");
                meta.put("logs_sha256",hex(sha.digest()));
                meta.put("session_id",target.getName());
                StringJoiner metrics=new StringJoiner(",","{\"schema_version\":1,\"metrics\":[","]}");
                counters.forEach((k,v)->metrics.add("{\"name\":\"tdk."+k+"\",\"description\":\"events\",\"type\":\"counter\",\"value\":"+v+"}"));
                put(out,"metrics.json",metrics.toString());
                put(out,"trace.json",trace.append("]}").toString());
                boolean partial=colors==0 || spans!=256 || bad>0 || capped || expectedRows!=witnessRows || fieldsOk!=252;
                for(int phase=1;phase<=4;phase++)
                    partial|=frames[phase]!=65 || captured[phase]!=64 || poses[phase]!=64;
                if (meta.containsKey("sgsr_output") || counters.containsKey("sgsr")) {
                    partial|=counters.getOrDefault("sgsr",0)!=252 || accumulated==0;
                    meta.put("sgsr_output","private");
                    meta.put("sgsr_ok",Integer.toString(sgsr));
                    meta.put("sgsr_accumulated",Integer.toString(accumulated));
                    meta.put("target_panel_hz","60");
                    meta.put("target_render_fps","30");
                }
                meta.put("capture_status",partial?"partial":"recorded");
                put(out,"session.json","{\"schema_version\":1,\"temporal_schema\":8,\"metadata\":"+object(meta)+
                    ",\"records\":"+records+",\"malformed\":"+bad+",\"truncated\":"+capped+
                    ",\"frames_including_discovery\":"+Arrays.toString(frames)+",\"camera_fields_ok\":"+fieldsOk+",\"consensus\":"+Arrays.toString(poses)+"}");
            }
            if(tmp.length()>LIMIT || !tmp.renameTo(target)) throw new IOException("Falha ao gravar o ZIP");
        } finally { tmp.delete(); }
        return ("motion".equals(meta.get("test_mode"))?"B · Movimento · ":"SGSR2 "+sgsr+"/252 · histórico em "+accumulated+" · ")+spans+"/256 comparações de Z · "+colors+" grades RGB · "+fieldsOk+"/252 pares de movimento"+
            ("partial".equals(meta.get("capture_status"))?" · captura parcial":"");
    }
}
