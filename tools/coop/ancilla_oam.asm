; The partner's objects (docs/PLAN_COOP_OVERLAY.md §1.3): Sprite_Main's call to Ancilla_Main ($06:8394) comes here.
; While the host says a partner is near ($7F7B90) and an ancilla slot ($0C4A-$0C53) or a weapon tink ($0FAC) is out,
; the Y byte of the 128 OAM entries is kept at $7F7B00 before the ancillae run, and the entries whose Y they changed
; get a bit at $7F7B80 (entry n: byte n/8, bit n%8). $7F7B92 is the frame ($1A) the marks are for.
; Scratch: $7F7B91.

AncillaOam:
    PHP
    SEP #$30
    LDA.l $7F7B90 : BEQ .plain
    LDX.b #$09
-   LDA.l $7E0C4A,X : BNE .watch
    DEX : BPL -
    LDA.l $7E0FAC : BNE .watch
.plain
    PLP
    JML $888242                ; Ancilla_Main returns to Sprite_Main
.watch
    PHB
    LDA.b #$7E : PHA : PLB
    REP #$10
    LDX.w #$0000 : LDY.w #$0000
-   LDA.w $0801,Y : STA.l $7F7B00,X
    INY #4 : INX : CPX.w #$0080 : BNE -
    PLB
    PLP : PHP                  ; the caller's flags for Ancilla_Main
    JSL $888242
    PHB
    SEP #$30
    LDA.b #$7E : PHA : PLB
    REP #$10
    LDX.w #$0000 : LDY.w #$0000
.byte
    LDA.b #$80 : STA.l $7F7B91 ; the sentinel bit leaves through the carry after 8 entries
.entry
    LDA.w $0801,Y : CMP.l $7F7B00,X
    CLC : BEQ + : SEC : +
    LDA.l $7F7B91 : ROR : STA.l $7F7B91
    INY #4 : INX
    BCC .entry
    PHX
    REP #$20 : TXA : LSR #3 : DEC : TAX : SEP #$20
    LDA.l $7F7B91 : STA.l $7F7B80,X
    PLX
    CPX.w #$0080 : BNE .byte
    LDA.w $001A : STA.l $7F7B92
    PLB
    PLP
    RTL
