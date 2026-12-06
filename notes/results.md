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

4 way tournament tc 40/10 rounds

Rank Name                          Elo     +/-   Games   Score    Draw 
   1 SF1750                        248      68     150   80.7%    6.7% 
   2 ChessC2                        73      53     150   60.3%   12.7% 
   3 SF1550                        -26      54     150   46.3%    6.0% 
   4 SF1350                       -335      84     150   12.7%    4.0% 

5 way tournament with the first version also in the mix

Rank Name                          Elo     +/-   Games   Score    Draw 
   1 SF1750                        251      32     692   80.9%    3.5% 
   2 ChessC2                       117      25     691   66.2%   17.8% 
   3 SF1550                         10      25     692   51.4%    4.8% 
   4 ChessC1                      -103      24     694   35.6%   19.0% 
   5 SF1350                       -288      34     693   16.0%    4.0% 

Interesting to see that ChessC1 still scores better than Stockfish at its lowest level with just looking at material advantage,
and that adding piece positions into the mix increases the strength by more than 200 ELO.

ChessC3 adds some tracking on the king being attacked and that added up to some 9% speed increase.
This translates to a skill improvement that is measurable/probable but not very large:

Rank Name                          Elo     +/-   Games   Score    Draw 
   1 ChessC3                        30      13    2000   54.3%   31.0% 
   2 ChessC2                        23      13    2000   53.3%   29.9% 
   3 SF1550                        -53      15    2000   42.4%    8.7% 

ChessC4 adds incremental evaluation and brings another mild increase in skill:

Rank Name                          Elo     +/-   Games   Score    Draw 
   1 ChessC4                        46      11    2000   56.5%   45.1% 
   2 ChessC3                        20      11    2000   52.8%   46.0% 
   3 SF1550                        -66      15    2000   40.6%   11.0% 

ChessC5 switches to piece lists and bitmaps, which seems to make it worse:

Rank Name                          Elo     +/-   Games   Score    Draw 
   1 ChessC4                        76      15    1500   60.7%   28.9% 
   2 ChessC3                        19      14    1500   52.8%   40.2% 
   3 ChessC5                       -29      14    1500   45.8%   32.5% 
   4 SF1550                        -66      17    1500   40.7%    7.7% 
