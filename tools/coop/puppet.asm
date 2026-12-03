; The co-op hooks in the ROM. tools/coop/gen_puppet_c.py assembles this file onto a blank ROM into
; core/z3gen/z3_puppet_data.c, which z3_rom_coop_hooks installs in co-op runs. The partners themselves are drawn by the
; host over the picture (core/coop/smz3_coop_draw.c); the ROM puppet that drew one partner a frame is gone.
; The give hook (GiveHook, $B8:8000, which z3_rom_coop_hooks puts on the frame hook at $00:8056): $7F7740 the item ($FF:
; none, the location only marked), $7F7741 the request. When the item's location is in the room the player stands in, or is an overworld area's item, the
; host also writes $7F7742 (word) its bit and $7F7744 (word) where: GiveMark (live_open.asm) gives nothing if the player
; took it first, else marks it taken here in the same frame (a chest opens under the held-up item, an item lying there
; goes away). It goes on through PuppetFrame ($B8:8100): the frame hook it follows, then the live chests and doors, the
; partners on the map and the partners' torches.
lorom

org $868394
    JSL AncillaOam

org $80811E
    JSL SfxRing : NOP #2

org $B88000
GiveHook:
    PHP
    SEP #$30
    LDA.l $7F7741 : BEQ .done
    LDA.l $7E0010 : CMP.b #$07 : BEQ + : CMP.b #$09 : BNE .done : +   ; 07 dungeon or 09 overworld
    LDA.l $7E0011 : BNE .done   ; its submodule 0
    LDA.l $7E005D : BNE .done   ; Link on foot
    LDA.l $7E004D : BNE .done   ; not knocked back
    LDA.l $7E02E4 : BNE .done   ; not held by a cutscene
    LDA.l $7E0112 : BNE .done   ; the game not paused
    JSR GiveNow
.done
    PLP
    JML PuppetFrame

GiveNow:
    PHB : PHX : PHY
    LDA.b #$7E : PHA : PLB
    LDA.b #$00 : STA.l $7F7741   ; the request taken
    REP #$30
    JSR GiveMark : BCS .back     ; the player has it already: nothing given
    SEP #$30
    LDA.l $7F7740 : CMP.b #$FF : BEQ .back   ; FF: only marked (rupees the finder's counter shares)
    TAY
    LDA.b #$00 : STA.w $02E9     ; received from someone, held up
    JSL $87999D                  ; Link_ReceiveItem
.back
    SEP #$30
    PLY : PLX : PLB
    RTS
warnpc $B88100

org $B88100
PuppetFrame:
    JSL $A18000          ; the frame hook this one follows (z3_rom_coop_hooks fills it in)
    JSL LiveOpen
    JSL MapPartners
    JSL LiveTorch
    RTL

incsrc "live_open.asm"
incsrc "map_partners.asm"
incsrc "ancilla_oam.asm"
incsrc "sfx_ring.asm"
