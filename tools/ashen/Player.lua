-- ASHEN FRONT: لاعب بكاميرا من فوق الكتف + إطلاق نار + ذخيرة + صحة
local SPAWN = {0, 1.0, 0}
local SENS = 0.18
local yaw, pitch = 0, 14
local hp, mag, reserve = 100, 30, 90
local fireCd, reloadT, hitT, headT, flashT, hurtT = 0, 0, 0, 0, 0, 0
local round = 0
local lastShotAt = -10

local function clamp(v, a, b) if v < a then return a elseif v > b then return b end return v end

local function respawn()
    hp, mag, reserve, reloadT, fireCd = 100, 30, 90, 0, 0
    self:set_position(SPAWN[1], SPAWN[2], SPAWN[3])
    hind.set('state', 0); hind.set('player_hp', 100)
    hind.set('dmg_player', 0)
end

function update(dt)
    local x, y, z = self:get_position()
    if y < -8 then self:set_position(SPAWN[1], SPAWN[2], SPAWN[3]); x, y, z = SPAWN[1], SPAWN[2], SPAWN[3] end
    local state = hind.get('state', 0)

    -- إعادة اللعب بزر إعادة التحميل بعد النهاية
    if state ~= 0 and hind.button('reload') then
        round = round + 1; hind.set('round', round); respawn(); state = 0
    end

    -- نظر
    yaw = yaw - hind.axis('lookx') * SENS
    pitch = clamp(pitch + hind.axis('looky') * SENS, -25, 60)
    hind.set_move_yaw(yaw, true)
    self:set_rotation(0, yaw, 0)

    -- ضرر قادم من الأعداء
    local d = hind.get('dmg_player', 0)
    if d > 0 and state == 0 then
        hp = hp - d; hurtT = 0.25
        if hp <= 0 then hp = 0; hind.set('state', 2); state = 2 end
    end
    hind.set('dmg_player', 0); hind.set('player_hp', hp)

    -- أنيميشن حسب الحركة
    local mx, my = hind.axis('horizontal'), hind.axis('vertical')
    local mv = math.sqrt(mx * mx + my * my)
    if state == 2 then self:play_anim('death', false)
    elseif mv > 0.7 then self:play_anim('run_loop', true, 1.0)
    elseif mv > 0.1 then self:play_anim('walk_loop', true, 1.0)
    else self:play_anim('idle_loop', true) end

    -- كاميرا فوق الكتف
    local ty = y + 0.75
    hind.set_camera(x, ty, z, yaw, pitch, 4.2)
    local cp, sp, cy, sy = math.cos(math.rad(pitch)), math.sin(math.rad(pitch)), math.cos(math.rad(yaw)), math.sin(math.rad(yaw))
    local fx, fy, fz = -sy * cp, -sp, -cy * cp        -- اتجاه النظر

    -- إعادة تعبئة
    if reloadT > 0 then
        reloadT = reloadT - dt
        if reloadT <= 0 then
            local need = 30 - mag; local take = math.min(need, reserve)
            mag = mag + take; reserve = reserve - take
        end
    elseif state == 0 and hind.button('reload') and mag < 30 and reserve > 0 then
        reloadT = 1.8
    end

    -- إطلاق
    fireCd = fireCd - dt
    if state == 0 and reloadT <= 0 and hind.button('fire') and fireCd <= 0 and mag > 0 then
        fireCd = 0.11; mag = mag - 1; flashT = 0.06
        local hit = hind.raycast(x, ty, z, fx, fy, fz, 150)
        if hit then
            local n = hit.object:get_name()
            if n:sub(1, 3) == 'Bot' then
                local key = 'hp_' .. n
                local cur = hind.get(key, 100)
                if cur > 0 then
                    local _, by, _ = hit.object:get_position()
                    local head = hit.py > by + 0.55
                    local dmg = head and 100 or 34
                    hind.set(key, cur - dmg); hitT = 0.18; if head then headT = 0.5 end
                    hind.set('shot_' .. n, 1)      -- ليرد العدو
                end
            end
        end
        if mag == 0 and reserve > 0 then reloadT = 1.8 end
    end
    if mag == 0 and reserve == 0 and state == 0 then hind.set('noammo', 1) end

    -- عدّ الأعداء
    local bots = hind.find_all('Bot')
    local alive = 0
    for i = 1, #bots do if hind.get('hp_' .. bots[i]:get_name(), 100) > 0 then alive = alive + 1 end end
    if state == 0 and alive == 0 and #bots > 0 then hind.set('state', 1); state = 1 end

    -- واجهة
    hitT = hitT - dt; headT = headT - dt; flashT = flashT - dt; hurtT = hurtT - dt
    hind.hud_text('cross', hitT > 0 and 'x' or '+', 0.5, 0.5, hitT > 0 and 34 or 26, hitT > 0 and 1 or 1, hitT > 0 and 0.2 or 1, hitT > 0 and 0.2 or 1)
    hind.hud_bar('hpbg', 0.03, 0.05, 0.22, 0.035, 1, 0.1, 0.1, 0.1)
    hind.hud_bar('hp', 0.03, 0.05, 0.22, 0.035, hp / 100, hurtT > 0 and 1 or 0.2, hurtT > 0 and 0.3 or 0.85, 0.2)
    hind.hud_text('hptxt', 'الصحة ' .. hp, 0.03, 0.025, 15, 1, 1, 1)
    local ammo = reloadT > 0 and 'إعادة تعبئة...' or (mag .. ' / ' .. reserve)
    hind.hud_text('ammo', ammo, 0.80, 0.05, 20, 1, 0.9, 0.3)
    hind.hud_text('left', 'الأعداء: ' .. alive, 0.42, 0.025, 16, 1, 0.6, 0.6)
    hind.hud_text('head', headT > 0 and 'طلقة رأس!' or '', 0.42, 0.62, 22, 1, 0.8, 0.2)
    if state == 1 then hind.hud_text('end', 'انتصرت! اضغط (تعبئة) لجولة جديدة', 0.25, 0.42, 26, 0.3, 1, 0.4)
    elseif state == 2 then hind.hud_text('end', 'خسرت... اضغط (تعبئة) للإعادة', 0.27, 0.42, 26, 1, 0.3, 0.3)
    else hind.hud_text('end', '', 0.3, 0.42, 26) end
end
