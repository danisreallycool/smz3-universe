; Co-op partners on the game's own world map (module 0E, submodule 07, $0200 4-6, the map loaded): Link's map head, in each partner's colour, where
; the partner is. Included by puppet.asm; PuppetFrame calls MapPartners every frame, after the game's frame.
; The host writes $7F7AA0 how many (0-3) and, from $7F7AA2, 6 bytes each: x and y in the overworld's pixels (as $22 and
; $20 are, in the world the map shows) and the OAM attributes (the colour). They take OAM entries 120-122.
; The map's own routine places them, as it places its markers: $0A:C3B1 turns the spot at $7EC10A/$7EC108 (x, y) into
; screen x, y at $0E/$0F, carry set when it is on the map's screen (clear: off it), for either zoom. It ends with RTS,
; so it is reached with the address before an RTL of that bank ($0A:BA4E) as its return.
; Scratch: $7F7AC0-$7F7AC5 (Link's spot kept, the entry being drawn).

MapPartners:
    PHP
    SEP #$30
    PHB : LDA.b #$8A : PHA : PLB                 ; the map routine multiplies through $4202, so a bank that sees the registers
    LDA.b $10 : CMP.b #$0E : BNE .no
    LDA.b $11 : CMP.b #$07 : BNE .no
    LDA.w $0200 : CMP.b #$04 : BCC .no         ; from the brightening to the darkening: not over the fade to black
    CMP.b #$07 : BCS .no
    LDA.l $8AC3B1 : CMP.b #$AD : BNE .no    ; the routine and the RTL where vanilla has them, or nothing is drawn
    LDA.l $8ABA4E : CMP.b #$6B : BEQ .go
.no
    JMP .out
.go
    REP #$20
    LDA.l $7EC108 : STA.l $7F7AC0
    LDA.l $7EC10A : STA.l $7F7AC2
    SEP #$20
    LDA.b #$00 : STA.l $7F7AC4
.next
    LDA.l $7F7AC4 : ASL #2 : TAX
    LDA.b #$F0 : STA.w $09E1,X              ; hidden unless placed below
    LDA.l $7F7AC4 : CMP.l $7F7AA0 : BCC + : JMP .skip : +
    STA.b $00 : ASL : CLC : ADC.b $00 : ASL : TAX   ; its record: entry * 6
    REP #$20
    LDA.l $7F7AA2,X : STA.l $7EC10A
    LDA.l $7F7AA4,X : STA.l $7EC108
    SEP #$20
    LDA.l $7F7AA6,X : STA.l $7F7AC5
    JSL MapSpot
    BCS + : JMP .skip : +
    LDA.l $7F7AC4 : ASL #2 : TAX
    LDA.b $0E : SEC : SBC.b #$08 : STA.w $09E0,X
    LDA.b $0F : SEC : SBC.b #$08 : STA.w $09E1,X
    LDA.b #$00 : STA.w $09E2,X              ; the head's char, as the map draws Link's
    LDA.l $7F7AC5 : STA.w $09E3,X
    LDA.l $7F7AC4 : TAX
    LDA.b #$02 : STA.w $0A98,X              ; 16 x 16
.skip
    LDA.l $7F7AC4 : INC : STA.l $7F7AC4 : CMP.b #$03 : BCS + : JMP .next : +
    REP #$20
    LDA.l $7F7AC0 : STA.l $7EC108
    LDA.l $7F7AC2 : STA.l $7EC10A
.out
    SEP #$30
    PLB
    PLP
    RTL

; $0A:C3B1 with the RTL at $0A:BA4E as its return: carry as it leaves it
MapSpot:
    PEA.w $BA4D
    JML $8AC3B1
