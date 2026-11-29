In the table below ChessC2 is the second iteration of the chess engine which implements piece position values. SF1350, SF1550 and SF1750 are stockfish engines capped at different approximate ELO levels.

```bash
cutechess-cli \
   -engine conf=Stockfish name=SF1350 option.UCI_LimitStrength=true option.UCI_Elo=1350 \
   -engine conf=Stockfish name=SF1550 option.UCI_LimitStrength=true option.UCI_Elo=1550 \
   -engine conf=Stockfish name=SF1750 option.UCI_LimitStrength=true option.UCI_Elo=1750 \ 
   -engine conf=ChessC2 \
   -concurrency 8 \
   -each tc=40/10 \
   -rounds 50
```

4 way tournament tc 40/10 rounds 50 (so 300 games in total)

Rank Name                          Elo     +/-   Games   Score    Draw 
   1 SF1750                        248      68     150   80.7%    6.7% 
   2 ChessC2                        73      53     150   60.3%   12.7% 
   3 SF1550                        -26      54     150   46.3%    6.0% 
   4 SF1350                       -335      84     150   12.7%    4.0% 

SPRT: llr 0 (0.0%), lbound -inf, ubound inf

Player: SF1350
   "Draw by 3-fold repetition": 5
   "Draw by fifty moves rule": 1
   "Loss: Black mates": 65
   "Loss: White mates": 63
   "Win: Black mates": 9
   "Win: White mates": 7
Player: SF1550
   "Draw by 3-fold repetition": 8
   "Draw by fifty moves rule": 1
   "Loss: Black mates": 37
   "Loss: White mates": 39
   "Win: Black mates": 31
   "Win: White mates": 34
Player: SF1750
   "Draw by 3-fold repetition": 8
   "Draw by fifty moves rule": 2
   "Loss: Black mates": 14
   "Loss: White mates": 10
   "Win: Black mates": 60
   "Win: White mates": 56
Player: ChessC2
   "Draw by 3-fold repetition": 19
   "Loss: Black mates": 24
   "Loss: White mates": 26
   "Win: Black mates": 40
   "Win: White mates": 41

