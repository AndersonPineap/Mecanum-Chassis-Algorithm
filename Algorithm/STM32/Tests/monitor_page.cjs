// Run with Node 18+. Simulate a Web Serial byte stream, without a serial device.
const fs=require('node:fs'),vm=require('node:vm'),path=require('node:path'),assert=require('node:assert/strict');
const html=fs.readFileSync(path.join(__dirname,'../tools/传感器监测.html'),'utf8');
const script=html.split('<script>')[1].split('</script>')[0];
const ui=Object.fromEntries([...html.matchAll(/id="([^"]+)"/g)].map(m=>[m[1],{}]));
ui.wheels.insertRow=()=>({cells:[],insertCell(){const cell={};this.cells.push(cell);return cell}});
const sent=[],input=[];
const port={
  open:async cfg=>assert.equal(cfg.baudRate,115200),close:async()=>{},
  readable:{getReader:()=>({
    read:async()=>input.length?{value:Buffer.from(input.shift())}:{done:true},releaseLock(){}
  })},
  writable:{getWriter:()=>({write:async v=>sent.push(Buffer.from(v).toString()),releaseLock(){}})}
};
vm.runInNewContext(script,{
  document:{getElementById:id=>ui[id]},navigator:{serial:{requestPort:async()=>port}},
  TextEncoder,TextDecoder,setInterval,clearInterval
});
const v2=mode=>['V2',mode,1800,...Array(26).fill(0)].join(',')+'\n';
const post='POST,DriverBoard,PASS,1,1,0,1\n';
(async()=>{
  input.push(post);
  await ui.openPort.onclick();
  input.push(v2('MONITOR'),'POST,DriverBoard,FAIL,2,1,0,1\n');
  await ui.openPort.onclick();
  assert.deepEqual(sent,[]);
  ui.log.value=v2('MONITOR')+post;
  ui.parse.onclick();
  assert.deepEqual(sent,[]);
  for(const [bus,label] of [['1,1,0,0,1','正常'],['1,0,1,9,1','已恢复'],['1,0,1,9,0','未就绪'],['1,0,1,99,1','等待']]){
    ui.log.value=v2('MONITOR')+'BUS,DriverBoard,'+bus+'\n';
    ui.parse.onclick();
    assert.match(ui.bus.textContent,new RegExp(label));
  }
  const sample=v2('MONITOR');
  ui.log.value=sample+'POST,DriverBoard,WAIT,0,0,0,0\nCAL,DriverBoard,'+sample.split(',')[2]+',1,72,4\n';
  ui.parse.onclick();
  assert.match(ui.post.textContent,/72\/100/);
  for(const [fault,ready,reset,at,label] of [[2048,0,0x4000000,12000,'12 秒'],[128,1,0x14000000,0,'软件复位'],[2048,0,0x4000000,3000,'静止校零'],
      [2048,1,0x4000000,3000,'后来已恢复'],[2048,1,0x4000000,4100,'^$'],[0,1,0x4000000,0,'^$']]){
    const f=v2('MONITOR').trim().split(',');
    f[2]=6000;f[4]=f[5]=fault;f[9]=ready;f[26]=reset;f[28]=at;
    ui.log.value=f.join(',');
    ui.parse.onclick();
    assert.match(ui.reason.textContent,new RegExp(label));
  }
  for(const mode of ['MONITOR','BENCH','RACE']){
    input.push(v2(mode)+post.slice(0,7),post.slice(7)+'BUS,DriverBoard,1,0,','1,9,1\n');
    await ui.openPort.onclick();
    assert.match(ui.bus.textContent,/已恢复/);
    assert.match(ui.links.textContent,/PASS/);
    assert.match(ui.time.textContent,new RegExp(mode));
  }
  input.push(v2('MONITOR')+'CAL,DriverBoard,1800,1,100,4\n');
  await ui.openPort.onclick();
  assert.match(ui.post.textContent,/100\/100/);
  assert.deepEqual(sent,[]);
  console.log('PASS monitor page: fragmented POST, all modes, malformed and offline inputs');
})().catch(err=>{console.error(err);process.exitCode=1});
