; Co-op puppet prototype (docs/coop/S3_PUPPET_B.md), standalone ALttP base; applied with asar onto a generated z3 ROM:
;   asar --fix-checksum=off tools/coop/puppet_proto.asm seed.sfc
; Without bit 2 it draws the local Link's current body (chars $00/$02, his own tiles) at a second world position.
; With bit 2 the partner's number (marker tile $7F7718) is drawn over the head from char $24.
; $7F7700 bit 0: on; bit 1: position latched. Writing 01 latches Link's position + 24 px in x.
; bit 2: own pose: body frame j in $7F7716 (word), tiles uploaded to the follower cells (chars $20/$22) in NMI
; $7F7710/12: x, y (world), $7F7714: layer ($EE), $7F7718: marker tile (0-3)
lorom

!orig = read3($808057)

org $808056
    JSL PuppetFrame

org $808B62
    JSL PuppetNMI : NOP

org $B88000
PuppetFrame:
    JSL !orig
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
    LDA.b #$0C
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
    ; head
    LDY.w #$0000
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
    LDY.w #$0000
    LDA.b #$02 : STA ($92),Y : INY : STA ($92),Y
    ; the marker over the head: an 8x8 tile in char $24, over everything
    LDA.b $08 : BEQ .nomark
    LDY.w #$0008
    LDA.b $00 : CLC : ADC.b #$04 : STA ($90),Y : INY
    LDA.b $02 : SEC : SBC.b #$09 : STA ($90),Y : INY
    LDA.b #$24 : STA ($90),Y : INY
    LDA.b #$3E : STA ($90),Y
    LDY.w #$0002 : LDA.b #$00 : STA ($92),Y
.nomark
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

incsrc "puppet_marker_tiles.asm"
