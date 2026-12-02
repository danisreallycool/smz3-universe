; The co-op partner's puppet (docs/coop/S3_PUPPET_B.md), from tools/coop/puppet_proto.asm. tools/coop/gen_puppet_c.py
; assembles it onto a blank ROM into core/z3gen/z3_puppet_data.c, which z3_rom_coop_hooks installs in co-op runs.
; The host writes, every frame: $7F7710/12 the partner's x, y (world), $7F7714 layer ($EE), $7F7716 body frame j
; (word), $7F7718 marker tile (0-3, the partner's seat), then $7F7700 = 07 (on, placed, own pose), or 00 to hide it.
; Sword and shield, as the partner's game drew them: $7F7730/32 the sword's tile rows in work RAM (top, bottom: uploaded to
; chars $24-$25/$34-$35, where the marker goes while no sword shows), $7F7734/36 the shield's (to chars $0C-$0D/$1C-$1D),
; $7F7739 bit 0 sword, bit 1 shield; $7F7738 how many entries (up to 8, the shadow's among them) at $7F7750, 5 bytes
; each: x and y from the puppet's position, char (already moved to those cells), attributes, size bits. The first $7F773A of them were in front
; of Link's body (the shield facing down), so they take the OAM entries before the body's; the rest go after the marker.
; PuppetFrame is reached by the co-op give hook's JML and returns with RTL to the game's frame hook call.
; The give hook (GiveHook, $B8:8000, which z3_rom_coop_hooks puts on the frame hook at $00:8056): $7F7740 the item ($FF:
; none, the location only marked), $7F7741 the request. When the item's location is in the room the player stands in, or is an overworld area's item, the
; host also writes $7F7742 (word) its bit and $7F7744 (word) where: GiveMark (live_open.asm) gives nothing if the player
; took it first, else marks it taken here in the same frame (a chest opens under the held-up item, an item lying there
; goes away).
lorom

org $808B62
    JSL PuppetNMI : NOP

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
    PHP
    SEP #$30
    PHB : LDA.b #$7E : PHA : PLB
    LDA.l $7F7700 : AND.b #$01 : BNE + : JMP .out : +
    LDA.b $11 : BEQ + : JMP .out : +
    LDA.b $10 : CMP.b #$07 : BEQ .ok : CMP.b #$09 : BEQ .ok : CMP.b #$0B : BEQ .ok : JMP .out
.ok
    LDA.l $7F7700 : AND.b #$02 : BNE .latched
    REP #$20
    LDA.b $22 : CLC : ADC.w #$0018 : STA.l $7F7710
    LDA.b $20 : STA.l $7F7712
    SEP #$20
    LDA.b $EE : STA.l $7F7714
    LDA.l $7F7700 : ORA.b #$02 : STA.l $7F7700
.latched
    REP #$20
    LDA.l $7F7710 : SEC : SBC.b $E2 : CMP.w #$00F0 : BCC + : JMP .out : +
    STA.b $00
    LDA.l $7F7712 : SEC : SBC.b $E8 : CMP.w #$00D0 : BCC + : JMP .out : +
    STA.b $02
    ; in front of Link when below him, behind otherwise
    LDA.l $7F7712 : CMP.b $20
    SEP #$30
    LDA.b #$2C   ; 11 entries: head, torso, marker, 8 for the sword, shield and shadow
    BCC .behind
    JSL $8DBA88 ; OAM_AllocateFromRegionC
    BRA .alloc
.behind
    JSL $8DBA84 ; OAM_AllocateFromRegionB
.alloc
    LDA.l $7F7700 : AND.b #$04 : BEQ + : LDA.l $7EF3CC : BEQ + : JMP .out : +   ; a follower has the cells
    STZ.b $08
    LDA.l $7F7700 : AND.b #$04 : BEQ + : LDA.b #$20 : STA.b $08 : +
    LDA.b #$20 : STA.b $06
    LDA.l $7F7714 : BEQ + : LDA.b #$10 : STA.b $06 : +
    REP #$30
    LDA.b $08 : AND.w #$00FF : BEQ .localj
    LDA.l $7F7716 : AND.w #$01FF : BRA .j
.localj
    LDA.w $0100 : LSR
.j
    STA.b $04 : ASL : CLC : ADC.b $04 : TAX   ; j * 3
    SEP #$20
    LDA.l $8D8002,X : STA.b $07   ; tile nibbles: head flags (high), torso flags (low)
    LDY.w #$0001   ; all 11 entries hidden unless filled below
-   LDA.b #$F0 : STA ($90),Y : INY #4 : CPY.w #$002D : BCC -
    STZ.b $0E      ; the gear entries in front of the body come first
    LDA.b $08 : BEQ .nf
    LDA.l $7F773A : CMP.b #$09 : BCS .nf : STA.b $0E
.nf
    ; head
    REP #$20 : LDA.b $0E : AND.w #$00FF : ASL #2 : TAY : SEP #$20
    LDA.l $8D8001,X : CLC : ADC.b $00 : STA ($90),Y : INY
    LDA.l $8D8000,X : CLC : ADC.b $02 : STA ($90),Y : INY
    LDA.b $08 : STA ($90),Y : INY
    LDA.b $07 : AND.b #$F0 : CMP.b #$F0 : BNE +
        DEY : LDA.b #$F0 : DEY : STA ($90),Y : INY : INY : LDA.b #$00   ; not drawn: off screen
    +
    ORA.b $06 : ORA.b #$0E : STA ($90),Y : INY
    ; torso
    LDA.b $00 : STA ($90),Y : INY
    LDA.b $02 : CLC : ADC.b #$08 : STA ($90),Y : INY
    LDA.b $08 : ORA.b #$02 : STA ($90),Y : INY
    LDA.b $07 : ASL #4 : CMP.b #$F0 : BNE +
        DEY : DEY : LDA.b #$F0 : STA ($90),Y : INY : INY : LDA.b #$00
    +
    ORA.b $06 : ORA.b #$0E : STA ($90),Y
    REP #$20 : LDA.b $0E : AND.w #$00FF : TAY : SEP #$20
    LDA.b #$02 : STA ($92),Y : INY : STA ($92),Y
    ; the marker over the head: an 8x8 tile in char $24, over everything, while the sword does not take that cell
    LDA.l $7F7739 : AND.b #$01 : BNE .nomark
    LDA.b $08 : BEQ .nomark
    REP #$20 : LDA.b $0E : AND.w #$00FF : ASL #2 : CLC : ADC.w #$0008 : TAY : SEP #$20
    LDA.b $00 : CLC : ADC.b #$04 : STA ($90),Y : INY
    LDA.b $02 : SEC : SBC.b #$09 : STA ($90),Y : INY
    LDA.b #$24 : STA ($90),Y : INY
    LDA.b #$3E : STA ($90),Y
    REP #$20 : LDA.b $0E : AND.w #$00FF : INC #2 : TAY : SEP #$20
    LDA.b #$00 : STA ($92),Y
.nomark
    ; the partner's sword and shield entries, from the puppet's position
    LDA.b $08 : BEQ .out
    LDA.l $7F7738 : BEQ .out : CMP.b #$09 : BCS .out : STA.b $0A
    STZ.b $0B
    LDX.w #$0000
.entry
    LDA.b $0B : CMP.b $0E : BCC + : CLC : ADC.b #$03 : +   ; behind the body: after head, torso and marker
    STA.b $0C
    REP #$20 : AND.w #$00FF : ASL #2 : TAY : SEP #$20
    LDA.l $7F7750,X : CLC : ADC.b $00 : STA ($90),Y : INY
    LDA.l $7F7751,X : CLC : ADC.b $02 : STA ($90),Y : INY
    LDA.l $7F7752,X : STA ($90),Y : INY
    LDA.l $7F7753,X : STA ($90),Y : INY
    REP #$20 : LDA.b $0C : AND.w #$00FF : TAY : SEP #$20
    LDA.l $7F7754,X : AND.b #$02 : STA ($92),Y
    INX #5
    INC.b $0B
    DEC.b $0A : BNE .entry
.out
    SEP #$30
    PLB
    PLP
    RTL

; NMI, after the game's last core DMA (so after its follower uploads): the partner's body tiles into the follower cells
PuppetNMI:
    LDA.b #$01 : STA.w $420B
    PHP : PHX : PHY
    SEP #$20 : REP #$10
    LDA.l $7F7700 : AND.b #$05 : CMP.b #$05 : BEQ + : JMP .out : +
    LDA.l $7EF3CC : BEQ + : JMP .out : +
    LDA.b #$80 : STA.l $002115
    LDA.b #$01 : STA.l $004300
    LDA.b #$18 : STA.l $004301
    LDA.l $7E00BC : STA.l $004304
    REP #$20
    LDA.l $7F7716 : AND.w #$01FF : ASL : TAX
    LDA.l $809396,X : STA.l $7F7720
    LDA.l $8095F4,X : STA.l $7F7722
    LDY.w #$4200 : LDA.l $7F7720 : JSR .dma
    LDY.w #$4300 : LDA.l $7F7720 : CLC : ADC.w #$0200 : JSR .dma
    LDY.w #$4220 : LDA.l $7F7722 : JSR .dma
    LDY.w #$4320 : LDA.l $7F7722 : CLC : ADC.w #$0200 : JSR .dma
    SEP #$20 : LDA.b #$7E : STA.l $004304 : REP #$20   ; the sword's and shield's rows, from work RAM
    LDA.l $7F7739 : AND.w #$0002 : BEQ +
        LDY.w #$40C0 : LDA.l $7F7734 : JSR .dma
        LDY.w #$41C0 : LDA.l $7F7736 : JSR .dma
    +
    LDA.l $7F7739 : AND.w #$0001 : BEQ +
        LDY.w #$4240 : LDA.l $7F7730 : JSR .dma
        LDY.w #$4340 : LDA.l $7F7732 : JSR .dma
        BRA .out
    +
    SEP #$20 : LDA.b #MarkerTiles>>16 : STA.l $004304 : REP #$20
    LDA.l $7F7718 : AND.w #$0003 : ASL #5 : CLC : ADC.w #MarkerTiles : STA.l $004302
    LDA.w #$4240 : STA.l $002116
    LDA.w #$0020 : STA.l $004305
    SEP #$20 : LDA.b #$01 : STA.l $00420B
.out
    PLY : PLX : PLP
    RTL
.dma
    STA.l $004302
    TYA : STA.l $002116
    LDA.w #$0040 : STA.l $004305
    SEP #$20 : LDA.b #$01 : STA.l $00420B : REP #$20
    RTS

incsrc "live_open.asm"
incsrc "map_partners.asm"
incsrc "ancilla_oam.asm"
incsrc "sfx_ring.asm"
incsrc "puppet_marker_tiles.asm"
