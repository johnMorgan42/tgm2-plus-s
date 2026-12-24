-- Plays the game with repeatable pseudo-random input and logs, for every frame, a digest of the video
-- memory; also every sound write, and full snapshots of the variables. env: OUT, SEED, FRAMES, DOWN, VS, VARS (hex)
local E=os.getenv
local out=E("OUT"); local seed=tonumber(E("SEED") or "1"); local last=tonumber(E("FRAMES") or "7200")
local down=tonumber(E("DOWN") or "0"); local vs=E("VS")=="1"; local vars=tonumber(E("VARS"),16)
local cpu=manager.machine.devices[":maincpu"]; local mem=cpu.spaces["program"]
local vid=io.popen("python3 "..E("DIGEST").." "..out..".frames","w")
local snd=io.open(out..".sound","w"); local dump=io.open(out..".vars","wb")
local inp=io.open(out..".inputs","wb")
local frame=0
tap=mem:install_write_tap(0x03100000,0x03100007,"y",function(o,d,m) snd:write(string.format("%d %x %x %x\n",frame,o&7,d,m)) end)
-- the game seeds its randomiser from how long it idled; FIXSEED=1 pins that counter so that runs can be compared
if E('FIXSEED')=='1' then tap2=mem:install_write_tap(vars+0xc,vars+0xf,'s',function(o,d,m) return 0 end) end
local ports=manager.machine.ioport.ports
local F={} for _,p in pairs(ports) do for n,f in pairs(p.fields) do F[n]=f end end
local function set(n,v) if F[n] then F[n]:set_value(v and 1 or 0) end end
local rs=seed*7919+1
local function rnd(n) rs=(rs*1103515245+12345)&0x7fffffff return (rs>>12)%n end
local hold={}
local B={"P1 Left","P1 Right","P1 Down","P1 Up","P1 Button 1","P1 Button 2","P1 Button 3","P1 Button 4",
         "P2 Left","P2 Right","P2 Down","P2 Up","P2 Button 1","P2 Button 2","P2 Button 3","P2 Button 4"}
local W={30,30,60,4,25,25,20,3}
local function play()
  local t=frame
  if t<600 then return end
  set("Coin 1",t%120<6 and (t<1300 or t%2400<700))
  local menu=t%3600   -- a fresh credit now and then
  set("1 Player Start",t%400>=394 or (t>=1290 and t<1296))
  set("2 Players Start",vs and t%200>190 and t>1500)
  if t<1420 then set("P1 Down",t>1310 and (t-1310)<down*10 and t%10<4) return end
  for i,n in ipairs(B) do
    if i<=8 or vs then
      if hold[n] and hold[n]>0 then hold[n]=hold[n]-1 else
        if hold[n]==0 then set(n,false) hold[n]=nil
        elseif rnd(1000)<W[(i-1)%8+1] then set(n,true) hold[n]=1+rnd((i-1)%8<3 and 14 or 3) end
      end
    end
  end
end
sub=emu.add_machine_frame_notifier(function()
  frame=frame+1
  if E("DEMO")~="1" then play() end
  vid:write(mem:read_range(0x04000000,0x04004fff,32,4)) vid:write(mem:read_range(0x04040000,0x04044fff,32,4))
  vid:write(mem:read_range(0x0405ff00,0x0405ffff,32,4))
  if frame%200==0 then dump:write(mem:read_range(vars,vars+0x519b3,32,4)) end
  if frame%1200==0 then manager.machine.screens[":screen"]:snapshot(out:match("[^/]*$")..string.format("_%05d.png",frame)) end
  inp:write(string.pack('>I4',ports[':INPUTS']:read()))
  if frame==last then inp:close() vid:close() snd:close() dump:close() manager.machine:exit() end
end)
