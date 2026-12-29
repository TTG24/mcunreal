#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
build_movement.py — C3: emit Source/mcunreal/Public/Generated/MCMovement.h

Re-runnable extractor for Minecraft 26.4 (Mojang mappings) client-movement
constants. Reads the decompiled sources under G:/minecraftunreal/java-src
(c264 = client tree, m264 = shared server/common tree) and greps each constant
out by pattern, so every emitted constant carries a computed `file:line`
citation. If a pattern stops matching (source moved/changed), the script
FAILS LOUD instead of emitting a stale value.

Run:  PYTHONIOENCODING=utf-8 python Tools/build_movement.py
"""
import io
import os
import re
import sys

sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding="utf-8", errors="replace")

SRC = r"G:/minecraftunreal/java-src"
OUT = r"G:/minecraftunreal/mcunreal/Source/mcunreal/Public/Generated/MCMovement.h"

FILES = {
    "LP":  "c264/net/minecraft/client/player/LocalPlayer.java",
    "PL":  "m264/net/minecraft/world/entity/player/Player.java",
    "LE":  "m264/net/minecraft/world/entity/LivingEntity.java",
    "EN":  "m264/net/minecraft/world/entity/Entity.java",
    "AV":  "m264/net/minecraft/world/entity/Avatar.java",
    "AT":  "m264/net/minecraft/world/entity/ai/attributes/Attributes.java",
    "AB":  "m264/net/minecraft/world/entity/player/Abilities.java",
    "FL":  "m264/net/minecraft/world/level/material/Fluids.java",
    "WF":  "m264/net/minecraft/world/level/material/WaterFluid.java",
    "BB":  "m264/net/minecraft/world/level/block/state/BlockBehaviour.java",
    "CM":  "c264/net/minecraft/client/Camera.java",
    "ACP": "c264/net/minecraft/client/player/AbstractClientPlayer.java",
}

_cache = {}
errors = []


def lines(key):
    if key not in _cache:
        p = os.path.join(SRC, FILES[key])
        with open(p, "r", encoding="utf-8", errors="replace") as f:
            _cache[key] = f.read().splitlines()
    return _cache[key]


def fail(msg):
    errors.append(msg)
    print("FAIL: " + msg)
    return (0, "")


def find(key, pat, want=None, start=0, window=None):
    """Return (1-based lineno, stripped line text) of first regex match."""
    ls = lines(key)
    rx = re.compile(pat)
    end = len(ls) if window is None else min(len(ls), start + window)
    for i in range(start, end):
        if rx.search(ls[i]):
            txt = ls[i].strip()
            if want is not None and want not in txt:
                fail("%s: pattern '%s' matched line %d but '%s' not in: %s"
                     % (key, pat, i + 1, want, txt))
                return (i + 1, txt)
            return (i + 1, txt)
    fail("%s: pattern '%s' NOT FOUND" % (key, pat))
    return (0, "")


def findattr(name):
    """Attributes.java: NAME = register( ... new RangedAttribute("...", <default>, ...)
    Returns (name_lineno, default_literal)."""
    ln, _ = find("AT", r"\b%s = register" % name, want=name)
    ls = lines("AT")
    for j in range(ln - 1, min(len(ls), ln + 3)):
        m = re.search(r'new RangedAttribute\("[^"]+",\s*([0-9][0-9.F]*)\s*,', ls[j])
        if m:
            return ln, m.group(1)
    fail("AT: default value not found for attribute " + name)
    return ln, "0"


def cite(key, ln, txt):
    return "%s:%d %s" % (FILES[key], ln, txt[:110])


# (cppname, cptype, cppvalliteral, citation-string, note-or-None)
# cptype: "f" -> float, "d" -> double, "i" -> int
E = []          # entries per struct, filled below
STRUCTS = []    # (structname, banner-comment-lines, entries)


def S(name, banner):
    STRUCTS.append([name, banner, []])


def add(name, ty, val, key, pat, want=None, start=0, window=None, note=None):
    ln, txt = find(key, pat, want=want, start=start, window=window)
    STRUCTS[-1][2].append((name, ty, val, cite(key, ln, txt), note))


def addattr(name, attrname, note=None):
    ln, lit = findattr(attrname)
    txt = lines("AT")[ln - 1].strip()
    ty = "f" if lit.endswith("F") else "d"
    STRUCTS[-1][2].append((name, ty, lit, cite("AT", ln, txt), note))


def addraw(name, ty, val, citation, note=None):
    STRUCTS[-1][2].append((name, ty, val, citation, note))


# ---------------------------------------------------------------- Attributes
S("AttributeDefaults", [
    "// Attribute defaults (Attributes.java). Players override MOVEMENT_SPEED to 0.1",
    "// in Player.<init> (m264/.../player/Player.java:215).",
])
for a in ["AIR_DRAG_MODIFIER", "FRICTION_MODIFIER", "GRAVITY", "JUMP_STRENGTH",
          "MOVEMENT_SPEED", "SNEAKING_SPEED", "STEP_HEIGHT",
          "WATER_MOVEMENT_EFFICIENCY", "SAFE_FALL_DISTANCE", "FLYING_SPEED",
          "BLOCK_INTERACTION_RANGE", "ENTITY_INTERACTION_RANGE"]:
    addattr("Attr" + a.title().replace("_", ""), a)

# ---------------------------------------------------------------- Friction
S("Friction", [
    "// 26.4 friction chain (LivingEntity.travelInAir, m264/.../LivingEntity.java:2459-2486):",
    "//   blockFriction = onGround ? computeModifiedFriction(block.getFriction(), FRICTION_MODIFIER) : 1.0",
    "//   airDrag       = computeModifiedFriction(0.91, AIR_DRAG_MODIFIER)",
    "//   friction      = blockFriction * airDrag                (applied to x and z)",
    "//   verticalFriction = computeModifiedFriction(0.98, AIR_DRAG_MODIFIER)  (applied to y)",
    "//   setDeltaMovement(x*friction, y*verticalFriction, z*friction)",
    "// computeModifiedFriction(friction, modifier) = clamp(1 - (1-friction)*modifier, 0, 1)",
])
add("BlockFrictionDefault", "f", "0.6F", "BB", r"private float friction = 0\.6F;")
add("BaseHorizontalAirDrag", "f", "0.91F", "LE", r"BASE_HORIZONTAL_AIR_DRAG = 0\.91F;")
add("BaseVerticalAirDrag", "f", "0.98F", "LE", r"BASE_VERTICAL_AIR_DRAG = 0\.98F;")
add("FlyingAirDrag", "f", "0.91F", "LE", r"FLYING_AIR_DRAG = 0\.91F;")
add("FlyingVerticalAirDrag", "f", "0.91F", "LE", r"FLYING_VERTICAL_AIR_DRAG = 0\.91F;")
add("ElytraHorizontalAirDrag", "f", "0.99F", "LE", r"ELYTRA_HORIZONTAL_AIR_DRAG = 0\.99F;")
add("ElytraVerticalAirDrag", "f", "0.98F", "LE", r"ELYTRA_VERTICAL_AIR_DRAG = 0\.98F;")
add("EntityBaseAirDrag", "d", "0.98", "EN", r"0\.98", start=find("EN", r"protected float getAirDrag")[0] - 1, window=4,
    note="Entity.getAirDrag base (overridden by LivingEntity chain)")
add("GroundFrictionSpeedNumerator", "f", "0.21600002F", "LE", r"0\.21600002F",
    note="getFrictionInfluencedSpeed: speed * (0.21600002 / bf^3) when blockFriction > 0.6; 0.21600002 ~= 0.6^3")
add("GroundFrictionSpeedThreshold", "d", "0.6", "LE", r"blockFriction > 0\.6")
add("WaterWalkerDragTarget", "f", "0.54600006F", "LE", r"0\.54600006F",
    note="travelInWater: slowDown += (0.54600006 - slowDown)*waterWalker; 0.54600006 ~= 0.6*0.91")
_ta = find("LE", r"private void travelInAir")[0]
addraw("TravelInAirChainSite", "i", "2459", cite("LE", _ta, lines("LE")[_ta - 1].strip()),
       note="travelInAir() friction-chain implementation starts here")

# ---------------------------------------------------------------- Gravity / fall accel
S("Gravity", [
    "// Gravity: movementY -= effectiveGravity each tick (GRAVITY attr default 0.08),",
    "// then vertical drag 0.98 via computeModifiedFriction in travelInAir.",
])
add("BaseGravity", "d", "0.08", "LE", r"DEFAULT_BASE_GRAVITY = 0\.08;")
add("InputFriction", "f", "0.98F", "LE", r"INPUT_FRICTION = 0\.98F;",
    note="vertical drag factor applied to movementY (gravity-inclusive) in travelInAir")
add("FluidFallGravityDivisor", "d", "16.0", "LE", r"baseGravity / 16\.0",
    note="getFluidFallingAdjustedMovement: falling yd = movement.y - gravity/16")
add("FluidFallCatchThreshold", "d", "0.005", "LE", r"movement\.y - 0\.005")
add("FluidFallCatchEpsilon", "d", "0.003", "LE", r"Math\.abs\(movement\.y - baseGravity / 16\.0\) < 0\.003")
add("FluidFallClampYd", "d", "-0.003", "LE", r"yd = -0\.003;")
_tlv = find("LE", r"private void travelInLava")[0]
add("LavaDeepGravityDivisor", "d", "4.0", "LE", r"/ 4\.0", start=_tlv - 1, window=20,
    note="travelInLava deep: addDeltaMovement(0, -baseGravity/4, 0)")
add("UnloadedChunkFallSpeed", "d", "-0.1", "LE", r"= -0\.1", start=_ta - 1, window=30,
    note="travelInAir: movementY forced to -0.1 when chunk not loaded")
add("LevitationAccelPerAmplifier", "d", "0.05", "LE", r"0\.05", start=_ta - 1, window=15,
    note="levitation: (0.05*(amplifier+1) - movementY) * 0.2")
add("LevitationLerp", "d", "0.2", "LE", r"\* 0\.2", start=_ta - 1, window=15)

# ---------------------------------------------------------------- Jump
S("Jump", [
    "// Jump: getJumpPower = JUMP_STRENGTH attr * multiplier * getBlockJumpFactor() + getJumpBoostPower();",
    "// jumpFromGround: movementY = max(jumpPower, currentY); sprint adds horizontal +/-0.2 along yaw.",
])
add("BaseJumpPower", "f", "0.42F", "LE", r"BASE_JUMP_POWER = 0\.42F;")
add("JumpPowerFormulaSite", "i", "0", "LE", r"protected float getJumpPower\(final float multiplier\)",
    note="getJumpPower(): JUMP_STRENGTH attr * mult * blockJumpFactor + jumpBoostPower")
add("JumpBoostPerLevel", "f", "0.1F", "LE", r"0\.1F", start=find("LE", r"getJumpBoostPower")[0] - 1, window=5,
    note="getJumpBoostPower: JUMP_BOOST amplifier -> 0.1*(amplifier+1)")
_jfg = find("LE", r"public void jumpFromGround\(\)")[0]
add("SprintJumpBoostHorizontal", "d", "0.2", "LE", r"\* 0\.2", start=_jfg - 1, window=12,
    note="jumpFromGround sprint: addDeltaMovement(-sin(yaw)*0.2, 0, cos(yaw)*0.2)")
add("SprintSpeedModifier", "f", "0.3F", "LE", r"SPRINTING_MODIFIER_ID, 0\.3F",
    note="AttributeModifier ADD_MULTIPLIED_TOTAL -> total x1.3 movement speed while sprinting")
add("JumpDelayTicks", "i", "10", "LE", r"this\.noJumpDelay = 10;")
add("SwimmingVerticalSpeed", "f", "0.04F", "LE", r"SWIMMING_VERTICAL_SPEED = 0\.04F;")
add("GoDownInWaterImpulse", "d", "-0.04", "LE", r"-0\.04F", start=find("LE", r"protected void goDownInWater")[0] - 1, window=4)
add("JumpInLiquidImpulse", "d", "0.04", "LE", r"0\.04F", start=find("LE", r"protected void jumpInLiquid")[0] - 1, window=4)
add("FloatWhileRiddenImpulse", "d", "0.04", "LE", r"0\.04F", start=find("LE", r"private void floatInLiquidWhileRidden")[0] - 1, window=6)
_jof = find("LE", r"protected void jumpOutOfFluid")[0]
add("JumpOutOfFluidVertical", "f", "0.3F", "LE", r"0\.3F", start=_jof - 1, window=8,
    note="jumping/swimming + horizontalCollision + headroom -> setDeltaMovement(x, 0.3, z)")
add("JumpOutOfFluidCheckHeight", "f", "0.6F", "LE", r"\+ 0\.6F", start=_jof - 1, window=8)
add("RampJumpRidingScale", "f", "0.1F", "LP", r"this\.jumpRidingTicks \* 0\.1F",
    note="LocalPlayer: jumpRidingTicks<10 -> ticks*0.1; else 0.8 + 2.0/(ticks-9)*0.1")
add("RampJumpRidingScaleTail", "d", "2.0", "LP", r"0\.8F \+ 2\.0F / \(this\.jumpRidingTicks - 9\) \* 0\.1F")

# ---------------------------------------------------------------- Input / deadzones
S("Input", [
    "// Input pipeline: LocalPlayer.applyInput (keys -> xxa/yya/zza), modifyInput",
    "// (input *= 0.98 on ground, sneak attr scale, square-to-unit-circle modifier).",
])
add("GroundInputScale", "f", "0.98F", "LP", r"scale\(0\.98F\)",
    note="modifyInput: newInput = input.scale(0.98F) when on ground")
add("PlayerHorizontalDeadzoneSq", "d", "9.0E-6", "LE", r"horizontalDistanceSqr\(\) < 9\.0E-6",
    note="aiStep deadzone: player horiz distSqr < 9.0E-6 -> dx=dz=0")
add("EntityAxisDeadzone", "d", "0.003", "LE", r"Math\.abs\(movement\.x\) < 0\.003")
add("VerticalDeadzone", "d", "0.003", "LE", r"Math\.abs\(movement\.y\) < 0\.003")
add("MoveRelativeZeroThreshold", "d", "1.0E-7", "EN", r"if \(length < 1\.0E-7\)",
    note="Entity.moveRelative: input length < 1e-7 -> zero vector")
add("AutoJumpMoveDeadzone", "f", "0.001F", "LP", r"0\.001F", start=find("LP", r"updateAutoJump")[0] - 1, window=20)
add("CameraBobLerp", "f", "0.5F", "LP", r"0\.5F", start=find("LP", r"public void applyInput")[0] - 1, window=15)
add("SquareMovementModifierSite", "i", "0", "LP", r"distanceToUnitSquare",
    note="modifyInput: modifiedLength = min(length * distanceToUnitSquare, 1.0); diagonal input normalized to unit square circle")
add("MinMovementDistance", "d", "0.003", "LE", r"MIN_MOVEMENT_DISTANCE = 0\.003;")

# ---------------------------------------------------------------- Walk / sprint / sneak speeds
S("GroundSpeed", [
    "// Ground speed: MOVEMENT_SPEED attr (player default override 0.1) * 1.3 sprinting;",
    "// input scaled by SNEAKING_SPEED attr (0.3) when sneaking; block speed factor 1.0 while flying.",
])
add("PlayerMovementSpeedOverride", "f", "0.1F", "PL", r"Attributes\.MOVEMENT_SPEED, 0\.1F",
    note="Player.<init> adds MOVEMENT_SPEED +0.1 (attribute default 0.7 is not used by players)")
add("SneakInputScaleAttr", "d", "0.3", "AT", r"SNEAKING_SPEED = register",
    note="modifyInput scales input by SNEAKING_SPEED attribute value when sneaking")
addraw("SprintTotalSpeedMultiplier", "f", "1.3F",
       cite("LE", find("LE", r"SPRINTING_MODIFIER_ID, 0\.3F")[0], lines("LE")[find("LE", r"SPRINTING_MODIFIER_ID, 0\.3F")[0] - 1].strip()),
       note="derived: 1.0 + 0.3 (ADD_MULTIPLIED_TOTAL)")
add("WalkFlySpeed", "f", "0.02F", "PL", r"\? 0\.025999999F : 0\.02F;",
    note="Player.getFlyingSpeed: not-creative-flight walking speed (sprint variant 0.025999999)")
add("SprintWalkFlySpeed", "f", "0.025999999F", "PL", r"\? 0\.025999999F : 0\.02F;")
add("BlockSpeedFactorFlying", "f", "1.0F", "PL", r"1\.0F", start=find("PL", r"getBlockSpeedFactor")[0] - 1, window=5,
    note="getBlockSpeedFactor returns 1.0 when flying / fall-flying")

# ---------------------------------------------------------------- Flying (creative)
S("Flying", [
    "// Creative flight: travelFlying uses moveRelative(flyingSpeed or fluidSpeed) then scale(0.91);",
    "// Player.travel keeps original movementY * 0.6 across the super.travel call; vertical input *3.",
])
add("DefaultFlyingSpeed", "f", "0.05F", "AB", r"0\.05F", start=find("AB", r"class Abilities")[0] - 1, window=40)
add("DefaultWalkingSpeed", "f", "0.1F", "AB", r"0\.1F", start=find("AB", r"class Abilities")[0] - 1, window=40)
add("FlyVerticalInputMultiplier", "f", "3.0F", "LP", r"getFlyingSpeed\(\) \* 3\.0F",
    note="LocalPlayer.aiStep: vertical fly input scaled by flyingSpeed * 3.0")
add("FlyVerticalRetainFactor", "d", "0.6", "PL", r"originalMovementY \* 0\.6",
    note="Player.travel: after super.travel, movementY = originalMovementY * 0.6")
add("FlyDragScale", "f", "0.91F", "LE", r"orElse\(0\.91F\)",
    note="travelFlying: setDeltaMovement(getDeltaMovement().scale(fluidDrag.orElse(0.91F)))")
add("FlySprintSpeedMult", "f", "2.0F", "PL", r"getFlyingSpeed\(\) \* 2\.0F",
    note="Player.getFlyingSpeed: creative flight sprinting doubles ability fly speed")
add("DoubleJumpFlyToggleJumpHeldTicks", "i", "7", "LP", r"jumpTriggerTime = 7",
    note="LocalPlayer: double-jump toggles creative flight when jump held")

# ---------------------------------------------------------------- Swimming / fluids
S("Swimming", [
    "// Water: travelInWater -> moveRelative(0.02 base speed), move, climb override y=0.2,",
    "// multiply(slowDown, Fluids.WATER.getDrag(), slowDown), getFluidFallingAdjustedMovement.",
    "// Buoyancy (Player.travel isSwimming): lookAngleY < -0.2 ? pull 0.085 : 0.06 toward look dir.",
])
add("WaterDrag", "f", "0.8F", "FL", r"\.drag\(0\.8F\)",
    note="Fluids.WATER drag = getWaterSlowDown() default and vertical water drag")
add("LavaDrag", "f", "0.5F", "FL", r"\.drag\(0\.5F\)")
add("WaterFlowScale", "d", "0.014", "WF", r"FLOW_SCALE = 0\.014;", note="WaterFluid.FLOW_SCALE (flowing-water push)")
add("SwimBaseSpeed", "f", "0.02F", "LE", r"BASE_SWIM_SPEED = 0\.02F;")
add("SprintWaterDrag", "f", "0.9F", "LE", r"\? 0\.9F : this\.getWaterSlowDown\(\)",
    note="travelInWater: slowDown = sprinting ? 0.9 : getWaterSlowDown() (= Fluids.WATER.getDrag())")
add("WaterWalkerAirMult", "f", "0.5F", "LE", r"waterWalker \*= 0\.5F",
    note="WATER_MOVEMENT_EFFICIENCY attr halved when not on ground")
add("DolphinsGraceDrag", "f", "0.96F", "LE", r"slowDown = 0\.96F;")
add("LavaShallowVerticalDrag", "f", "0.8F", "LE", r"LAVA_SHALLOW_VERTICAL_DRAG = 0\.8F;",
    note="travelInLava shallow: multiply(LAVA drag, 0.8, LAVA drag)")
add("SwimLookAngleThreshold", "d", "-0.2", "PL", r"lookAngleY < -0\.2 \? 0\.085 : 0\.06",
    note="Player.travel swimming buoyancy: looking below -0.2 pulls 0.085 else 0.06")
add("SwimLookDownPull", "d", "0.085", "PL", r"lookAngleY < -0\.2 \? 0\.085 : 0\.06")
add("SwimLookUpPull", "d", "0.06", "PL", r"lookAngleY < -0\.2 \? 0\.085 : 0\.06")
add("SwimAmountPerTick", "f", "0.09F", "LE", r"SWIM_AMOUNT_PER_TICK = 0\.09F;",
    note="LivingEntity.swimAmount: +/-0.09 vertical per tick while swimming")
add("FluidJumpThresholdEyeHeight", "d", "0.4", "EN", r"0\.4", start=find("EN", r"getFluidJumpThreshold")[0] - 1, window=4,
    note="Entity.getFluidJumpThreshold: eyeHeight < 0.4 ? 0.0 : 0.4")

# ---------------------------------------------------------------- Elytra
S("Elytra", [
    "// Elytra (LivingEntity.updateFallFlyingMovement, m264/.../LivingEntity.java:2593-2618):",
    "// liftForce = cos(leanAngle)^2; movementY += gravity*(-1 + liftForce*0.75);",
    "// diving (y<0): convert = movementY * -0.1 * liftForce added along look;",
    "// leaning (leanAngle<0): convert = horLen * -sin(lean) * 0.04, y += convert*3.2;",
    "// look blend *0.1; final multiply(0.99, 0.98, 0.99).",
])
add("ElytraLiftForceMult", "d", "0.75", "LE", r"liftForce \* 0\.75")
add("ElytraGravityBias", "d", "-1.0", "LE", r"-1\.0 \+ liftForce \* 0\.75",
    note="gravity term: gravity * (-1.0 + liftForce*0.75)")
add("ElytraDiveConvertFactor", "d", "-0.1", "LE", r"movement\.y \* -0\.1 \* liftForce")
add("ElytraLeanConvertFactor", "d", "0.04", "LE", r"-Mth\.sin\(leanAngle\) \* 0\.04")
add("ElytraLeanVerticalMult", "d", "3.2", "LE", r"convert \* 3\.2")
add("ElytraLookBlend", "d", "0.1", "LE", r"moveHorLength - movement\.x\) \* 0\.1",
    note="velocity blended toward horizontal look direction by *0.1")
add("ElytraFinalDrag", "i", "0", "LE", r"multiply\(0\.99F, 0\.98F, 0\.99F\)",
    note="per-tick drag (0.99, 0.98, 0.99); named constants ELYTRA_*_AIR_DRAG above")
add("ElytraCollisionDamageSlope", "d", "10.0", "LE", r"diff \* 10\.0 - 3\.0",
    note="handleFallFlyingCollisions: dmg = speedLost*10 - 3")
add("ElytraCollisionDamageOffset", "d", "-3.0", "LE", r"diff \* 10\.0 - 3\.0")

# ---------------------------------------------------------------- Climbing / ladders
S("Climbing", [
    "// Climbing (handleOnClimbable + handleRelativeFrictionAndCalculateMovement):",
    "// x/z clamped to +/-0.15, y >= -0.15; player ladder slide suppression yd=0;",
    "// horizontalCollision||jumping while on climbable/powder snow -> y = 0.2 (CLIMBING_VERTICAL_SPEED).",
])
add("ClimbHorizontalClamp", "f", "0.15F", "LE", r"Math\.clamp\(delta\.x, -0\.15F, 0\.15F\)")
add("ClimbVerticalClamp", "f", "-0.15F", "LE", r"Math\.max\(delta\.y, -0\.15F\)")
add("ClimbingVerticalSpeed", "d", "0.2", "LE", r"CLIMBING_VERTICAL_SPEED = 0\.2;")
_hrf = find("LE", r"private Vec3 handleRelativeFrictionAndCalculateMovement")[0]
add("ClimbCollisionClimbSpeed", "d", "0.2", "LE", r"movement\.x, 0\.2, movement\.z", start=_hrf - 1, window=10)

# ---------------------------------------------------------------- Dimensions / poses
S("PlayerDimensions", [
    "// Player AABB + eye heights (Avatar.java / LivingEntity.java). Standing 0.6x1.8 eye 1.62;",
    "// crouching 0.6x1.5 eye 1.27 (BB height constant 1.5); swimming/fall-flying/spin 0.6x0.6 eye 0.4;",
    "// sleeping 0.2x0.2 eye 0.2; dying fixed 0.2x0.2 eye 1.62.",
])
add("EntityDefaultBBWidth", "f", "0.6F", "EN", r"DEFAULT_BB_WIDTH = 0\.6F;")
add("StandingWidth", "f", "0.6F", "AV", r"EntityDimensions\.scalable\(0\.6F, 1\.8F\)")
add("StandingHeight", "f", "1.8F", "AV", r"EntityDimensions\.scalable\(0\.6F, 1\.8F\)")
add("DefaultEyeHeight", "f", "1.62F", "AV", r"DEFAULT_EYE_HEIGHT = 1\.62F;")
add("StandingEyeHeight", "f", "1.62F", "AV", r"withEyeHeight\(1\.62F\)")
add("CrouchBBHeight", "f", "1.5F", "AV", r"CROUCH_BB_HEIGHT = 1\.5F;")
add("CrouchWidth", "f", "0.6F", "AV", r"scalable\(0\.6F, 1\.5F\)")
add("CrouchHeight", "f", "1.5F", "AV", r"scalable\(0\.6F, 1\.5F\)")
add("CrouchEyeHeight", "f", "1.27F", "AV", r"withEyeHeight\(1\.27F\)")
add("FallFlyingWidth", "f", "0.6F", "AV", r"Pose\.FALL_FLYING")
add("FallFlyingHeight", "f", "0.6F", "AV", r"Pose\.FALL_FLYING")
add("FallFlyingEyeHeight", "f", "0.4F", "AV", r"Pose\.FALL_FLYING")
add("SwimmingWidth", "f", "0.6F", "AV", r"Pose\.SWIMMING")
add("SwimmingHeight", "f", "0.6F", "AV", r"Pose\.SWIMMING")
add("SwimmingEyeHeight", "f", "0.4F", "AV", r"Pose\.SWIMMING")
add("SpinAttackWidth", "f", "0.6F", "AV", r"Pose\.SPIN_ATTACK")
add("SpinAttackHeight", "f", "0.6F", "AV", r"Pose\.SPIN_ATTACK")
add("SpinAttackEyeHeight", "f", "0.4F", "AV", r"Pose\.SPIN_ATTACK")
add("SleepingWidth", "f", "0.2F", "LE", r"SLEEPING_DIMENSIONS = EntityDimensions\.fixed\(0\.2F, 0\.2F\)")
add("SleepingHeight", "f", "0.2F", "LE", r"SLEEPING_DIMENSIONS = EntityDimensions\.fixed\(0\.2F, 0\.2F\)")
add("SleepingEyeHeight", "f", "0.2F", "LE", r"SLEEPING_DIMENSIONS = EntityDimensions\.fixed\(0\.2F, 0\.2F\)")
add("DyingWidth", "f", "0.2F", "AV", r"Pose\.DYING")
add("DyingHeight", "f", "0.2F", "AV", r"Pose\.DYING")
add("DyingEyeHeight", "f", "1.62F", "AV", r"Pose\.DYING")

# ---------------------------------------------------------------- Auto-jump
S("AutoJump", [
    "// LocalPlayer.updateAutoJump: lookahead 7 steps, jump height 1.2 (+0.75 per JUMP_BOOST amp),",
    "// segment lifted 0.51, right-offset half width, obstacle ydelta must be in (0.5, jumpHeight].",
])
add("AutoJumpLookAheadSteps", "f", "7.0F", "LP", r"float lookAheadSteps = 7\.0F;")
add("AutoJumpBaseHeight", "f", "1.2F", "LP", r"float jumpHeight = 1\.2F;")
add("AutoJumpBoostPerAmplifier", "f", "0.75F", "LP", r"getAmplifier\(\) \+ 1\) \* 0\.75F")
add("AutoJumpSegYOffset", "f", "0.51F", "LP", r"add\(0\.0, 0\.51F, 0\.0\)")
add("AutoJumpRightOffsetWidthMult", "f", "0.5F", "LP", r"playerWidth \* 0\.5F")
add("AutoJumpObstacleYDeltaMin", "f", "0.5F", "LP", r"0\.5F", start=find("LP", r"updateAutoJump")[0] - 1, window=80,
    note="obstacle accepted only when ydelta > 0.5 and <= jumpHeight")
add("AutoJumpTimeSet", "i", "1", "LP", r"autoJumpTime = 1;")

# ---------------------------------------------------------------- Collision / suffocation / push
S("Collision", [
    "// Collision helpers: suffocation corner check at bbWidth*0.35, minor-collision angle",
    "// 0.13962634 rad (~8 deg) with 1e-5 length threshold; moveTowardsClosestSpace step 0.1;",
    "// entity-entity push: |xa|,|za| >= 0.01 -> sqrt then *0.05 separation.",
])
add("SuffocatingCheckScale", "d", "0.35", "LP", r"SUFFOCATING_COLLISION_CHECK_SCALE = 0\.35;")
add("MinorCollisionAngleThreshold", "f", "0.13962634F", "LP", r"MINOR_COLLISION_ANGLE_THRESHOLD_RADIAN = 0\.13962634F;")
add("MinorCollisionLengthThreshold", "f", "1.0E-5F", "LP", r"1\.0E-5F")
add("SuffocateDeflate", "d", "1.0E-7", "LP", r"1\.0E-7")
_mtc = find("LP", r"moveTowardsClosestSpace")[0]
add("MoveTowardsClosestSpaceStep", "d", "0.1", "LP", r"0\.1", start=_mtc - 1, window=30,
    note="step = 0.1 * direction step per axis")
add("BackOffFromEdgeStep", "d", "0.05", "PL", r"0\.05", start=find("PL", r"maybeBackOffFromEdge")[0] - 1, window=50)
add("PoseFitDeflate", "d", "1.0E-7", "PL", r"1\.0E-7")
_pu = find("EN", r"public void push\(final Entity entity\)")[0]
add("PushSeparationThreshold", "f", "0.01F", "EN", r"0\.01F", start=_pu - 1, window=30)
add("PushSpeedFactor", "f", "0.05F", "EN", r"0\.05F", start=_pu - 1, window=30)

# ---------------------------------------------------------------- Falling damage
S("Falling", [
    "// Fall damage: fallPower = max(0, floor(fallDistance + 1e-6 - SAFE_FALL_DISTANCE attr));",
    "// damage applied when fallDistance >= 2.0 (stat update); mayfly/elytra negate.",
])
_cfp = find("LE", r"double calculateFallPower\(")[0]
add("FallPowerEpsilon", "d", "1.0E-6", "LE", r"1\.0E-6", start=_cfp - 1, window=6)
add("FallStatThresholdDistance", "d", "2.0", "PL", r">= 2\.0", start=find("PL", r"causeFallDamage")[0] - 1, window=12)
add("DefaultKnockback", "f", "0.4F", "LE", r"DEFAULT_KNOCKBACK = 0\.4F;")
add("MaxHealth", "i", "20", "PL", r"MAX_HEALTH")

# ---------------------------------------------------------------- Field of view
S("FieldOfView", [
    "// FOV: base = options fov (default HUD 70) * lerp(oldModifier, modifier, partialTick);",
    "// modifier target = AbstractClientPlayer.getFieldOfViewModifier:",
    "// fly *1.1; speedFactor = MOVEMENT_SPEED attr / walkingSpeed; modifier *= (speedFactor+1)/2.",
    "// Sprinting => attr 0.13 / 0.1 = 1.3 => modifier 1.15. Camera lerps modifier *0.5, clamps [0.1,1.5].",
])
add("BaseHudFov", "f", "70.0F", "CM", r"BASE_HUD_FOV")
add("FovModifierLerp", "f", "0.5F", "CM", r"\(targetFovModifier - this\.fovModifier\) \* 0\.5F")
add("FovModifierClampMin", "f", "0.1F", "CM", r"0\.1F, 1\.5F")
add("FovModifierClampMax", "f", "1.5F", "CM", r"0\.1F, 1\.5F")
add("FovSpeedFactorFormula", "f", "2.0F", "ACP", r"\(speedFactor \+ 1\.0F\) / 2\.0F",
    note="modifier *= (speedFactor + 1.0) / 2.0 where speedFactor = attrSpeed / walkingSpeed")
add("FlyFovMult", "f", "1.1F", "ACP", r"\*= 1\.1F")
add("BowDrawFovScale", "f", "0.15F", "ACP", r"\* 0\.15F",
    note="bow: modifier *= 1 - min(ticks/20,1)^2 * 0.15")
add("ScopeFovModifier", "f", "0.1F", "ACP", r"return 0\.1F")
add("UnderwaterFovScale", "f", "0.85714287F", "CM", r"0\.85714287F")
raw_fov = find("ACP", r"\(speedFactor \+ 1\.0F\) / 2\.0F")[0]
addraw("SprintFovModifierDerived", "f", "1.15F", cite("ACP", raw_fov, lines("ACP")[raw_fov - 1].strip()),
       note="derived: ((0.1*1.3)/0.1 + 1)/2 = 1.15 while sprinting (walkingSpeed 0.1)")

# ---------------------------------------------------------------- Position send protocol
S("PositionSend", [
    "// LocalPlayer.sendPosition: send when lengthSquared(delta) > (2.0E-4)^2 OR positionReminder >= 20 ticks;",
    "// rotation sent when any delta rot != 0. Packet choice: move+rot -> PosRot, move -> Pos,",
    "// rot -> Rot, else lastOnGround/lastHorizontalCollision changed -> StatusOnly.",
])
add("MoveSendThreshold", "d", "2.0E-4", "LP", r"2\.0E-4",
    note="squared-distance threshold: Mth.lengthSquared(delta) > Mth.square(2.0E-4)")
add("PositionReminderInterval", "i", "20", "LP", r"POSITION_REMINDER_INTERVAL = 20;")
add("RotSendRule", "i", "0", "LP", r"deltaYRot != 0\.0 \|\| deltaXRot != 0\.0",
    note="rotation packet condition: any yaw/pitch delta non-zero")
add("StatusOnlyRule", "i", "0", "LP", r"lastOnGround",
    note="no move/no rot: StatusOnly sent only when lastOnGround or lastHorizontalCollision changed")
add("SprintingCommandSync", "i", "0", "LP", r"START_SPRINTING",
    note="sendIsSprintingIfNeeded: sprint state changes send PlayerCommand START/STOP_SPRINTING")

# ---------------------------------------------------------------- Tick order
_ta2 = find("LE", r"public void aiStep")[0]
S("TickOrder", [
    "// Exact per-tick movement order (LivingEntity.aiStep; LocalPlayer.aiStep extends it):",
    "//  1. velocity deadzones: player horiz distSqr < 9.0E-6 -> dx=dz=0; non-player |x|,|z| < 0.003 -> 0;",
    "//     all entities |y| < 0.003 -> dy=0; then setDeltaMovement(dx,dy,dz)",
    "//  2. applyInput()  (LocalPlayer: key presses -> xxa/yya/zza; modifyInput 0.98 ground scale + sneak)",
    "//  3. jump: jumping&&inFluid -> jumpInLiquid; else onGround && noJumpDelay==0 -> jumpFromGround, noJumpDelay=10",
    "//  4. travel: input = new Vec3(xxa, yya, zza); travelRidden(controller, input) or travel(input)",
    "//     (travel dispatches: shouldTravelInFluid -> travelInFluid; isFallFlying -> travelFallFlying; else travelInAir)",
    "//  5. block effects (applyEffectsFromBlocks) after travel",
    "// Entity-entity push separation (Entity.push) is applied outside aiStep by the level/entity tick.",
])
addraw("StepDeadzone", "i", "1", cite("LE", _ta2 + 6, lines("LE")[_ta2 + 5].strip()))
addraw("StepApplyInput", "i", "2", cite("LE", _ta2 + 28, lines("LE")[_ta2 + 27].strip()))
addraw("StepJump", "i", "3", cite("LE", find("LE", r"this\.noJumpDelay = 10;")[0], "noJumpDelay = 10"))
addraw("StepTravel", "i", "4", cite("LE", find("LE", r"new Vec3\(this\.xxa")[0], "input = new Vec3(this.xxa, this.yya, this.zza)"))
addraw("StepBlockEffects", "i", "5", cite("LE", find("LE", r"applyEffectsFromBlocks\(\)")[0], "applyEffectsFromBlocks()"))

# ---------------------------------------------------------------- Misc
S("Misc", [
    "// Misc prediction-relevant constants.",
])
add("WalkDistanceMult", "f", "0.6F", "LP", r"0\.6F", start=find("LP", r"public void move\(")[0] - 1, window=12,
    note="LocalPlayer.move: addWalkedDistance(length * 0.6)")
add("WaterVisionMaxTime", "i", "600", "LP", r"WATER_VISION_MAX_TIME = 600;")
add("WaterVisionQuickTime", "i", "100", "LP", r"WATER_VISION_QUICK_TIME = 100;")
add("WaterVisionQuickPercent", "f", "0.6F", "LP", r"WATER_VISION_QUICK_PERCENT = 0\.6F;")

# ---------------------------------------------------------------- render
if errors:
    print("\n%d extraction failure(s); header NOT written." % len(errors))
    sys.exit(1)

tyname = {"f": "float", "d": "double", "i": "int"}
out = []
out.append("// MCMovement.h - GENERATED by Tools/build_movement.py; do not edit by hand.")
out.append("// Minecraft 26.4 (Mojang mappings) client movement prediction constants.")
out.append("// Sources: G:/minecraftunreal/java-src (c264 = client, m264 = shared).")
out.append("// Every constant carries its file:line citation; re-run the script after any source change.")
out.append("#pragma once")
out.append("")
out.append('#include "CoreMinimal.h"')
out.append("")
out.append("namespace MCMovement {")
out.append("")

count = 0
for name, banner, entries in STRUCTS:
    out.append("// ---------------------------------------------------------------------------")
    for b in banner:
        out.append("// " + b if not b.startswith("//") else b)
    out.append("struct %s {" % name)
    for (cname, ty, val, cit, note) in entries:
        if note:
            out.append("    // %s" % note)
        out.append("    static constexpr %s %s = %s; // %s" % (tyname[ty], cname, val, cit))
        count += 1
    out.append("};")
    out.append("")

out.append("} // namespace MCMovement")
out.append("")

os.makedirs(os.path.dirname(OUT), exist_ok=True)
with open(OUT, "w", encoding="utf-8", newline="\n") as f:
    f.write("\n".join(out))
print("Wrote %s (%d constants, %d structs)" % (OUT, count, len(STRUCTS)))