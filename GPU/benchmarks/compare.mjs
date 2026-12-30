// Run from the repository root with UCRT64 first in PATH.
import {spawnSync} from 'node:child_process'
import {appendFileSync,writeFileSync} from 'node:fs'
import {cpus} from 'node:os'
const [profile='quick',device='-1',threshold='65536',versions='v1']=process.argv.slice(2)
if (!['quick','full'].includes(profile)) throw Error('Expected quick or full')
if(!['v1','both'].includes(versions))throw Error('Expected v1 or both')
const both=versions==='both'
const prefix='build/'+(both?'v2-':'')+profile
const output=prefix+'.csv', log=prefix+'.log'
const header='backend,device,driver,mode,width,threads,size,dataset,seed,B,batch,operation,repetitions,median_wall_ms,gpu_ms,MiB_s,speedup,pool_peak_bytes,path,status,reason'
writeFileSync(output,header+'\n')
writeFileSync(log,'')
const threads=process.env.OMP_NUM_THREADS||'6'
const cpu=cpus()[0].model.replaceAll(',',' ')
const modes=['serial','omp','eHost','eDevice']
function run(exe,args,timeout=180000){
 const res=spawnSync(exe,args,{encoding:'utf8',timeout,env:{...process.env,OMP_NUM_THREADS:threads,OMP_DYNAMIC:'FALSE'}})
 appendFileSync(log,[exe,...args].join(' ')+'\n'+(res.stderr||''))
 if(res.status!==0)throw Error(res.error?.message||'exit '+res.status+' '+res.stderr?.trim().split('\n').pop())
 return res.stdout.trim()
}
for(const mode of modes.slice(0,2)){
 const omp=mode==='omp'
 run('g++',['-std=c++17','-O3','-DNDEBUG','-Iinclude','GPU/benchmarks/main.cpp',
 'build/'+(omp?'omp-release':'release')+'/libfm_index.a',...(omp?['-fopenmp']:[]),'-o','build/'+mode+'.exe'])
}
const sizes=profile==='quick'?[1024,65536,1048576]:[1024,4096,16384,65536,262144,1048576,...[10,100,500,1024].map(x=>x*1048576)]
function row(...items){appendFileSync(output,items.join(',')+'\n')}
for(const n of sizes)for(const kind of ['random','natural','repetitive']){
 const base=new Map()
 const common=[n,kind,kind==='random'?'0x'+(0x9e3779b97f4a7c15n^BigInt(n)).toString(16):'fixed',256]
 for(const mode of modes)for(const width of mode.startsWith('e')?[128,256]:[0])
 for(const version of both&&width?['v1','v2']:['v1']){
 const gpu=width!==0, backend=gpu?(both?'vulkan-'+version:'vulkan'):mode
 const skip=reason=>row(backend,gpu?'':cpu,'',mode,width,'',...common,'','all',0,'','','','','','','skipped',reason)
 if(n>=1024*1048576){skip('uint32 SA exceeds 4 GiB with sentinel');continue}
 if(n>=500*1048576){skip('construction scratch exceeds safe GPU heap budget');continue}
 if(n>Number(process.env.FM_MAX_MIB||10)*1048576){skip('comparison time budget FM_MAX_MIB');continue}
 console.log(n,kind,backend,mode,width)
 try{
 const lines=run(gpu?'build/vulkan-release/GPU/gpu_benchmark.exe':'build/'+mode+'.exe',[kind,String(n),mode,String(width),device,threshold,version])
 for(const line of lines.split(/\r?\n/)){
 const [name,driver,t,op,batch,time,stamp,peak,path]=line.split(',')
 if(!op||!Number.isFinite(+time))throw Error('invalid row '+line)
 if(mode==='serial')base.set(op,+time)
 const bytes=batch>0?12*batch:n
 const throughput=['build','build+rle','fresh_build','rle','count','count_many','locate','locate_many'].includes(op)&&+time?bytes/1048576*1000/time:''
 row(backend,gpu?name:cpu,driver,mode,width,t,...common,batch,op,3,time,stamp,throughput,base.has(op)&&+time?base.get(op)/time:'',gpu?peak:'',path,'ok','')
 }
 }catch(err){
 row(backend,'','',mode,width,'',...common,'','all',0,'','','','','','','failed',err.message.replace(/[,\r\n]/g,' '))
 process.exitCode=1
 }
 }
}
