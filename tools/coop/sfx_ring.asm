; The player's sound effects for the partners (docs/PLAN_COOP_OVERLAY.md §1.4): the NMI's write of $012E to the APU
; ($00:811E) comes here first. Each effect waiting in $012E (port 2) or $012F (port 3) goes into the ring at $7F7AD0:
; how many (up to 8), then (port, id) pairs. The host reads and empties it after every frame.

SfxRing:
    PHP
    SEP #$30
    PHX
    LDA.l $7E012E : BEQ + : LDX.b #$02 : JSR .put : +
    LDA.l $7E012F : BEQ + : LDX.b #$03 : JSR .put : +
    PLX
    PLP
    LDA.w $012E : STA.w $2142   ; what the hook replaced
    RTL
.put
    PHA
    TXA : PHA
    LDA.l $7F7AD0 : CMP.b #$08 : BCS .full
    ASL : TAX
    PLA : STA.l $7F7AD1,X
    PLA : STA.l $7F7AD2,X
    LDA.l $7F7AD0 : INC : STA.l $7F7AD0
    RTS
.full
    PLA : PLA
    RTS
