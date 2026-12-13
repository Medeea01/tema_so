Podul cu greutate limitata

Parametrii variantei:
W = 4 (greutate maxima admisa pe pod, in tone)
K = 3 (numar maxim de masini din sens opus care pot intra inaintea unei masini care asteapta)
P = 1 (numar maxim de masini din acelasi sens, venite dupa ea, care pot depasi o masina care asteapta)
Sincronizare: numai semafoare POSIX (Linux) / numai semafoare CreateSemaphore (Windows).
Ambulante: fara (toate vehiculele sunt NORM)

Cum functioneaza sincronizarea:
Am folosit un semafor binar global (mutex_sem, initializat cu 1) ca sa protejez variabilele podului, cele doua cozi de asteptare (queue_n si queue_s) si scrierea in fisierul de log. Fiecare masina care nu poate intra imediat se blocheaza pe propriul ei semafor binar (initializat cu 0), deci nu exista busy-waiting. Cand o masina iese de pe pod, foloseste tehnica Passing the Baton: daca gaseste alta masina eligibila in coada, ii incrementeaza direct semaforul ei fara sa elibereze mutex_sem, ca sa nu se bage alta masina nou-sosita peste rand.

Cum am respectat regula f) (cel mult K = 3 masini din sens opus):
Fiecare masina care asteapta are un contor opp_count, care porneste de la 0 la momentul REQ si creste cu 1 de fiecare data cand intra pe pod o masina din sensul opus. Cat timp pe pod circula masini intr-un sens si in sensul opus asteapta cineva, sensul activ mai primeste masini doar daca prima masina din sensul opus are opp_count < K si lotul curent nu a intrat in golire (draining). Cand iese o masina din lotul curent si sensul opus asteapta, draining devine true, astfel incat podul se goleste rapid si preda trecerea celuilalt sens. Cand podul devine gol, choose_dir() da prioritate sensului in care prima masina are cel mai mare opp_count (sau alterneaza fata de ultimul sens la egalitate).

Cum am respectat regula g) (cel mult P = 1 depasiri din acelasi sens):
Fiecare masina primeste un numar de ordine (req_order) cand face REQ si are un contor same_overtakes (initial 0). Cand o masina intra pe pod, toate masinile din acelasi sens care asteptau cu un req_order mai mic primesc +1 la same_overtakes. In functia check_g(), o masina nu are voie sa intre daca in fata ei in coada exista o masina mai veche care a atins deja same_overtakes == P. Asa o masina de 3 tone poate fi depasita de cel mult o masina mai usoara venita dupa ea, dupa care urmatoarele masini usoare asteapta sa se elibereze podul pentru ea.

De ce regulile f) si g) nu contrazic regula e):
Regula e) spune ca o masina nu are voie sa fie tinuta pe loc fara motiv atunci cand pe pod nu sunt masini din sens opus, greutatea ei incape si nu asteapta nicio masina din sens opus.
1. Legat de regula f): limitarea dupa K masini si golirea podului (draining) se aplica doar cand exista cel putin o masina in coada din sensul opus. Daca coada opusa este goala, check_f() intoarce mereu true si masina intra imediat daca are loc.
2. Legat de regula g): daca nu asteapta nimeni din sens opus, dar o masina grea de 3 tone asteapta deja in coada, prima masina usoara venita dupa ea o depaseste si intra imediat (P = 1). A doua masina usoara care vine dupa ea se opreste nu fara motiv, ci fix ca sa poata intra masina grea si sa nu ramana blocata la nesfarsit.
