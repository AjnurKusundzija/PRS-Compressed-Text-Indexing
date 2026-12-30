import {spawnSync} from 'node:child_process'
import {mkdirSync,openSync,closeSync,readFileSync,writeFileSync,existsSync,readdirSync,copyFileSync} from 'node:fs'
import {cpus} from 'node:os'
import {createHash} from 'node:crypto'
import {createReadStream} from 'node:fs'
const [profile='smoke',run='local',device='-1']=process.argv.slice(2)
if(!/^[a-z0-9_-]+$/i.test(run))throw Error('run name')
if(!/^-?\d+$/.test(device))throw Error('device ordinal')
const dir='build/v3/'+run
mkdirSync(dir,{recursive:true})
const gpu='build/vulkan-release/GPU/gpu_profile.exe'
const env={...process.env,OMP_NUM_THREADS:process.env.OMP_NUM_THREADS||'6',OMP_DYNAMIC:'FALSE'}
const timeout=Number(env.V3_TIMEOUT_SECONDS||300)*1000
const jobs=[]
const versions=['serial','omp','v1','v2','v3']
const add=(kind,n,v,mode='eDevice',w=256,file='')=>jobs.push({kind,n,v,mode,w,file})
if(['files','500MB','1GB'].includes(profile)){
 const inputs=[]
 for(const tag of ['500MB','1GB']){
 if(profile!='files'&&tag!=profile)continue
 const file='build/v3/files/test-'+tag+'.txt'
 const [name,n,sha]=readFileSync(file+'.csv','utf8').trim().split(',')
 const hash=createHash('sha256')
 for await(const chunk of createReadStream(file))hash.update(chunk)
 if(hash.digest('hex').toUpperCase()!=sha)throw Error('SHA-256 '+name)
 inputs.push({name,n:+n,file})
 copyFileSync(file+'.csv',dir+'/'+name+'.csv')
 }
 for(const v of ['v3','serial','omp','v1','v2'])for(const {name,n,file} of inputs)add(name,n,v,'eDevice',256,file)
}else if(profile=='tuning'){
 for(const kind of ['random','natural','repetitive'])for(const mode of ['eHost','eDevice'])for(const w of [128,256])add(kind,1<<20,'v3',mode,w)
}else if(['smoke','main','100'].includes(profile)){
 for(const size of profile=='100'?[100]:profile=='main'?[1,10]:[1])
 for(const kind of (profile=='100'?['random','natural','repetitive']:['random','natural','repetitive','corpus','almost']))
 for(const v of (profile=='smoke'?['v3']:profile=='100'?['v3','v2','omp','serial','v1']:versions))add(kind,size*1048576,v)
}else if(profile!='summary')throw Error('files | 500MB | 1GB | smoke | main | 100 | tuning | summary')
// Prioritize the new implementation across all sizes before slower comparisons.
if(profile==='100')jobs.sort((a,b)=>['v3','v2','omp','serial','v1'].indexOf(a.v)-['v3','v2','omp','serial','v1'].indexOf(b.v))
const built=new Set()
function cpu(v){
 const path=dir+'/'+v+'.exe'
 if(!built.has(v)){
 const omp=v=='omp'
 const res=spawnSync('g++',['-O3','-DNDEBUG','-std=c++17','-Iinclude','GPU/benchmarks/profile.cpp','build/'+(omp?'omp-release':'release')+'/libfm_index.a',...(omp?['-fopenmp']:[]),'-o',path],{encoding:'utf8'})
 writeFileSync(dir+'/'+v+'-compile.log',res.stderr||'')
 if(res.status!==0)throw Error('compile '+v)
 built.add(v)
 }
 return path
}
function summary(){
 const lines=['dataset,bytes,backend,mode,width,device,threads,B,status,repetitions,build_ms,gpu_ms,MiB_s,path,pool_or_estimate_bytes,setup_ms,input_ms,allocation_ms,upload_ms,download_ms,period_ms,suffix_ms,bwt_ms,rank_ms,rle_ms,read_runs_ms,export_ms,count_ms,count_many_ms,locate_ms,locate_many_ms,slice_ms,reason']
 for(const f of readdirSync(dir).filter(f=>f.endsWith('.json')).sort()){
 const {job,status,reason,stem,threads}=JSON.parse(readFileSync(dir+'/'+f))
 const {kind,n,v,mode,w}=job
 const rows=readFileSync(stem+'.csv','utf8').trim().split(/\r?\n/).map(l=>l.split(','))
 const select=op=>rows.filter(r=>r[0]==op&&(+r[1]>0||op=='setup'||op=='input'))
 const median=(op,col=2)=>{
 const a=select(op).filter(r=>r[col]).map(r=>+r[col]).sort((a,b)=>a-b)
 return a.length?(a[(a.length-1)>>1]+a[a.length>>1])/2:''}
 const builds=select('build'),ok=status=='OK',ms=ok?median('build'):''
 const gpu=v.startsWith('v')
 lines.push([kind,n,v,gpu?mode:'',gpu?w:'',gpu?select('setup')[0]?.[4]:cpus()[0].model.trim(),threads,256,status,builds.length,ms,ok?median('build',3):'',ms?n/1048576*1000/ms:'',builds.at(-1)?.[4],Math.max(0,...rows.map(r=>+r[5]||0)),...['setup','input','allocation','upload','download','period','suffix','bwt','rank','rle','read_runs','export','count','count_many','locate','locate_many','slice'].map(op=>ok?median(op):''),reason].map(x=>String(x??'').replace(/[,\r\n]/g,' ')).join(','))
 }
 writeFileSync(dir+'/summary.csv',lines.join('\n')+'\n')
}
for(const job of jobs){
 if(env.V3_ONLY && !env.V3_ONLY.split(',').includes(job.v))continue
 const {kind,n,v,mode,w,file}=job
 const key=dir+'/'+[kind,n,v,mode,w,device,env.OMP_NUM_THREADS].join('-')
 if(env.V3_REPEAT!='1'&&existsSync(key+'.json')&&['OK','SKIP'].includes(JSON.parse(readFileSync(key+'.json')).status))continue
 if(existsSync(key+'.json')){
 const previous=JSON.parse(readFileSync(key+'.json'))
 if(!existsSync(previous.stem+'.attempt'))copyFileSync(key+'.json',previous.stem+'.attempt')
 }
 const stem=key+'-'+Date.now(),out=openSync(stem+'.csv','w'),err=openSync(stem+'.log','w')
 let status='ERROR',reason=''
 console.log(new Date().toISOString(),kind,n,v,mode,w)
 try{
 const exe=v.startsWith('v')?gpu:cpu(v)
 const r=spawnSync(exe,[v,...(file?['--file',file]:['--data',kind,String(n)]),mode,String(w),device],{env,timeout,stdio:['ignore',out,err]})
 status=r.status===0?'OK':r.status===77?'SKIP':r.error?.code=='ETIMEDOUT'?'TIMEOUT':'ERROR'
 if(status!='OK')reason=r.error?.message||readFileSync(stem+'.log','utf8').trim().split('\n').at(-1)||'exit '+r.status
 }catch(e){reason=e.message}finally{closeSync(out);closeSync(err)}
 const report=JSON.stringify({job,status,reason,stem,threads:v=='omp'?env.OMP_NUM_THREADS:1})
 writeFileSync(stem+'.attempt',report)
 writeFileSync(key+'.json',report)
 console.log(status,reason)
 summary()
 if(status=='ERROR')process.exitCode=1
}
summary()
