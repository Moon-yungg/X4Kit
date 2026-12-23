-- stand-ins for the engine around one presentation script; everything not listed returns 0/nil and is counted
local py, real, colours, W, H = ...
local cfun = {
  GetUIScale=function() return 1 end, GetHUDUIScale=function() return 1 end, GetHUDScaleOption=function() return "off" end,
  GetMenuWidthScale=function() return 1 end, GetWidgetSystemSizeOverride=function() return {x=-1,y=-1} end,
  GetLocalizedText=function(p,i,d) return d end, GetTextHeight=function(t,f,s) return s*1.5 end, GetTextWidth=function(t,f,s) return #t*s*0.5 end,
  GetNumAllColorMapEntries=function() return #colours end,
  IsVRMode=function() return false end, IsVROculusTouchActive=function() return false end, IsVRViveControllerActive=function() return false end,
}
stubbed={}
local C=setmetatable({}, {__index=function(_,n) return cfun[n] or function(...) stubbed["C."..n]=(stubbed["C."..n] or 0)+1 return 0 end end})
cfun.GetAllColorMapEntries=function(buf) for i,c in ipairs(colours) do buf[i-1]=c end return #colours end
local ffi=setmetatable({C=C,cdef=function() end,string=function(s) return type(s)=="string" and s or "" end,new=function(k,...) if k:find("Color") or k:find("%[%?%]") then return {} end return setmetatable({},{__index=function() return 0 end}) end},{__index=real})
function require(n) if n=="ffi" then return ffi elseif n=="utf8" then return {char=string.char,len=string.len} end error("refused "..n) end
unpack=unpack or table.unpack; table.unpack=table.unpack or unpack; table.pack=table.pack or function(...) return {n=select("#",...),...} end
getElement=function(p,e) return py.get(p,e) end; getAttribute=function(e,k) return py.getA(e,k) end
setAttribute=function(e,k,v) py.setA(e,k,v) end; clone=function(e,n) return py.clone(e,n) end
goToSlide=function(e,n) py.slide(e,n) end; getScreenInfo=function() return W,H end; getElapsedTime=function() return 10 end
SetDiffuseColor=function(e,r,g,b) py.setA(e,"diffuse.r",r) py.setA(e,"diffuse.g",g) py.setA(e,"diffuse.b",b) end
SetIcon=function(e,icon,r,g,b,async,w,h) py.setIcon(e,icon,r,g,b,w,h) end
GetFontHeight=function(f,s) return s*1.5 end; DebugError=function(m) errors[#errors+1]=tostring(m) end; errors={}; TraceBack=function() return "" end
IsFirstPerson=function() return false end
GetControllerInfo=function() return "mouseCursor" end; GetNumErrors=function() return 0 end
setmetatable(_G,{__index=function(_,n) if type(n)=="string" and n:match("^[A-Z][a-z]+[A-Z]%w*$|^x$") then end
  if type(n)=="string" and (n:match("^Notify") or n:match("^Get") or n:match("^Set") or n:match("^Is") or n:match("^Has") or n:match("^Register") or n:match("^Create") or n:match("^Prepare") or n:match("^Play") or n:match("^Lock") or n:match("^register") or n:match("^unregister") or n:match("^Release") or n:match("^Unset") or n:match("^Start") or n:match("^Stop")) then
    return function(...) stubbed[n]=(stubbed[n] or 0)+1 return nil end end end})
self={}
