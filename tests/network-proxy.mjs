import { createServer } from 'node:http';
import { spawn } from 'node:child_process';
import { writeFileSync, unlinkSync } from 'node:fs';
import { once } from 'node:events';
import { resolve } from 'node:path';
import assert from 'node:assert/strict';

// 本机模拟 HTTP 代理，故意断开第一次请求。静音 MPEG 帧不依赖在线服务。
const frame = Buffer.alloc(417);
frame.set([0xff, 0xfb, 0x90, 0x00]);
const meta = Buffer.alloc(33);
meta[0] = 2;
meta.write("StreamTitle='Demo - Track';", 1);
let attempts = 0;
let stalls = 0;
let live = 0;
const server = createServer((req, res) => {
    if(req.url==='http://two.invalid/playlist.m3u8') {
        res.writeHead(200,{'content-type':'application/vnd.apple.mpegurl'});
        return res.end('#EXTM3U\n#EXT-X-TARGETDURATION:2\n#EXTINF:2,\npart.mp3\n#EXT-X-ENDLIST\n');
    }
    if(req.url==='http://two.invalid/part.mp3') {
        res.writeHead(200,{'content-type':'audio/mpeg'});
        return res.end(Buffer.concat(Array(76).fill(frame)));
    }
    if(req.url.startsWith('http://radio.invalid/stall')) {
        stalls++;
        return;
    }
    if(req.url === 'http://radio.invalid/list?channel=1' && req.headers['x-station']==='demo') {
        if(++attempts === 1) return res.writeHead(503).end();
        res.writeHead(200,{'content-type':'audio/x-mpegurl'});
        return res.end('#EXTM3U\nhttp://radio.invalid/live\n');
    }
    if(req.url !== 'http://radio.invalid/live' || req.headers['x-station']) return res.writeHead(400).end();
    live++;
    res.writeHead(200,{'content-type':'audio/mpeg','icy-metaint':417});
    const timer=setInterval(()=>{
        res.write(frame);
        res.write(meta.subarray(0,8));
        res.write(meta.subarray(8));
    },18);
    res.on('close',()=>clearInterval(timer));
});
const targets=[];
server.on('connect',(req,socket)=>{
    targets.push(req.url);
    socket.end('HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\n\r\n');
});
server.listen(0,'127.0.0.1');
await once(server,'listening');
const path=resolve('proxy-'+process.pid+'.json');
try {
    writeFileSync(path, JSON.stringify({
        station:{id:'demo',name:'Demo',url:'http://radio.invalid/list?channel=1',headers:{'X-Station':'demo'}},
        groupProxy:{mode:'proxy'},
        network:{proxy:{enabled:false,mode:'http',host:'127.0.0.1',port:server.address().port},bufferMs:300}
    }),{flag:'wx'});
    const child=spawn(resolve('check-network.exe'),['--fixture',path],{stdio:'inherit',windowsHide:true});
    const [code]=await once(child,'exit');
    assert.equal(code,0);
    assert.equal(attempts,2);
    const manager=spawn(resolve('RadioManager/RadioManager.exe'),['--proxy-check',String(server.address().port)],{windowsHide:true,stdio:'inherit'});
    const [exitCode]=await once(manager,'exit');
    assert.equal(exitCode,0);
    assert.equal(live,3);
    assert.equal(stalls,1);
    console.log('Verified MP3 and HLS decoded first frames, HTTP errors, batching, cache, manual refresh and cancellation');
    assert.deepEqual(targets,['all','de1','fi1'].map(node=>node+'.api.radio-browser.info:443'));
    console.log('Verified Radio Browser proxy routing and failover');
    console.log('Verified HTTP proxy, query, header, retry, M3U and ICY title');
} finally {
    server.close();
    unlinkSync(path);
}
