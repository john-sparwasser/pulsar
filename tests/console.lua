-- 42 means pass. Codes 10–21 identify failed checks. No game ROM required.
local function ram(n) return emu.read(n, emu.memType.snesWorkRam, false) end
local function aram(n) return emu.read(n, emu.memType.spcMemory, false) end
local function dsp(n) return emu.read(n, emu.memType.spcDspRegisters, false) end
local function word(n) return aram(n) + 256 * aram(n+1) end
local function request(id) emu.write(0x1dfb, id, emu.memType.snesWorkRam) end

local frames, boot, busy, song = 0, nil, 0, nil
local before = {}
emu.addEventCallback(function()
    frames = frames + 1
    if frames > 360 then return emu.stop(10) end  -- boot timeout
    if not boot then
        if ram(0x10) == 0x55 then boot = frames end
        return
    end
    local t = frames - boot
    if t == 6 then
        if aram(0x3b) ~= 0 then return emu.stop(11) end -- unexpected boot effect
        request(0x40)
    elseif t > 6 and t < 100 then
        if ram(0x1dfd) == 0xff then busy = busy + 1 end
    elseif t == 100 then
        if busy < 2 then return emu.stop(12) end -- must span multiple NMIs
        if ram(0x1dfd) ~= 0x40 or ram(0x1dfe) ~= 0 then return emu.stop(13) end
        song = word(0x3f0)
        if aram(song + 0x4000 + 8) ~= 0xee then return emu.stop(14) end
        if dsp(0x5d) ~= aram(0x3f4) then return emu.stop(20) end
        if dsp(0x7d) ~= 15 or dsp(0x4d) ~= 128 then return emu.stop(15) end
        for i=0x400,song+0x4000+8 do before[i] = aram(i) end
        request(52)
    elseif t == 155 then
        if ram(0x1dfe) ~= 0 or aram(0x288) ~= 1 or aram(0x28f) ~= 0 then return emu.stop(16) end
        if dsp(0x5d) == aram(0x3f4) then return emu.stop(21) end
        if dsp(0x7d) ~= 0 or dsp(0x4d) ~= 0 then return emu.stop(17) end
        if dsp(0x2c) ~= 0 or dsp(0x3c) ~= 0 or dsp(0x78) ~= 0 then return emu.stop(18) end
        for i,value in pairs(before) do
            if aram(i) ~= value then return emu.stop(19) end -- driver/song/sample corruption
        end
        emu.stop(42)
    end
end, emu.eventType.startFrame)
