#include <fcntl.h>
#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* à commenter pour désactiver l'affichage */
// #define AFFICHE

/* nombre de cases constructibles minimal */
#define CONSMIN 10
/* probabilité qu'une case du bord ne soit pas constructible */
#define PROBPASCONS 10
/* nombre d'ilots par defaut */
#define NBILOTS 20

#ifdef AFFICHE
#include "graph.h"

/* taille du mur (pixels) */
#define CARRE 2
/* espace entre les pixels */
#define INTER 0
/* nombre de couleurs */
#define NBCOL 120
/* taux de rafraichissement de l'affichage */
#define REFRESH 20

/* fonction qui affiche un carre de cote CARRE dans la case (i,j) */
static void affichecarre(int i, int j) {
  for (int k = 0; k < CARRE; ++k)
    line(j * (CARRE + INTER) + k, i * (CARRE + INTER), j * (CARRE + INTER) + k,
         i * (CARRE + INTER) + CARRE - 1);
}
#endif /* AFFICHE */

/* fonction estconstructible : renvoie vrai si la case (i,j) est constructible
 */
static int estconstructible(size_t N, size_t M, int l[N][M], int i, int j) {
  if (l[i][j] == 0)
    return 0;
  else if ((l[i - 1][j] == 0 && l[i][j + 1] && l[i][j - 1] && l[i + 1][j - 1] &&
            l[i + 1][j] && l[i + 1][j + 1]) ||
           (l[i + 1][j] == 0 && l[i][j + 1] && l[i][j - 1] && l[i - 1][j - 1] &&
            l[i - 1][j] && l[i - 1][j + 1]) ||
           (l[i][j - 1] == 0 && l[i + 1][j] && l[i - 1][j] && l[i - 1][j + 1] &&
            l[i][j + 1] && l[i + 1][j + 1]) ||
           (l[i][j + 1] == 0 && l[i + 1][j] && l[i - 1][j] && l[i - 1][j - 1] &&
            l[i][j - 1] && l[i + 1][j - 1]))
    return 1;
  else
    return 0;
}

// Fonction d'échange (Issend / Recv)
void echange_fantomes(size_t N_local, size_t M, int l[N_local + 2][M], int rank, int size) {
    MPI_Status status;
    MPI_Request request; 

    int voisin_haut = (rank == 0) ? MPI_PROC_NULL : rank - 1;
    int voisin_bas  = (rank == size - 1) ? MPI_PROC_NULL : rank + 1;

    //  Échange avec le HAUT 
    // J'envoie ma première ligne réelle (l[1]) vers le HAUT 
    MPI_Issend(l[1], M, MPI_INT, voisin_haut, 0, MPI_COMM_WORLD, &request);
    
    // Je reçois ma ligne fantôme du BAS (l[N_local + 1]) venant du BAS 
    // Pendant que j'attends ici, mon envoi du dessus se fait en arrière-plan
    MPI_Recv(l[N_local + 1], M, MPI_INT, voisin_bas, 0, MPI_COMM_WORLD, &status);
    
    // J'attends que mon envoi vers le haut soit bien terminé avant de continuer
    MPI_Wait(&request, &status);


    //  Échange avec le BAS 
    // J'envoie ma dernière ligne réelle (l[N_local]) vers le BAS 
    MPI_Issend(l[N_local], M, MPI_INT, voisin_bas, 1, MPI_COMM_WORLD, &request);
    
    // Je reçois ma ligne fantôme du HAUT (l[0]) venant du HAUT 
    MPI_Recv(l[0], M, MPI_INT, voisin_haut, 1, MPI_COMM_WORLD, &status);
    
    // J'attends que mon envoi vers le bas soit terminé
    MPI_Wait(&request, &status);
}

int main(int argc, char* argv[argc + 1]) {
  //  Initialisation MPI
  MPI_Init(&argc, &argv);
  int rank, size;
  MPI_Comm_rank(MPI_COMM_WORLD, &rank);
  MPI_Comm_size(MPI_COMM_WORLD, &size);

  int i = 0, j = 0, nbilots = NBILOTS, nbcons;

  //  Lecture des arguments (N et M)
  if (argc > 1) nbilots = strtoull(argv[1], 0, 0);
  
  size_t N = 400;
  if (argc > 2) N = strtoull(argv[2], 0, 0);

  size_t M = 600;
  if (argc > 3) M = strtoull(argv[3], 0, 0);

  //  Calcul de la taille LOCALE (
  size_t my_N = N / size; 
  int start_row = rank * my_N;

  //  Allocation avec les 2 lignes fantômes (Haut et Bas)
  //  remplace le malloc(N) par malloc(my_N + 2)
  int(*l)[M] = malloc(sizeof(int[my_N + 2][M]));

  if (l == NULL) {
      fprintf(stderr, "Erreur mémoire sur rank %d\n", rank);
      MPI_Abort(MPI_COMM_WORLD, 1);
  }

  //  Aléatoire unique par processus
  srand(time(NULL) + rank);

  double demarrage = MPI_Wtime(), fin;

  
  /* initialise l : murs autour, vide a l'interieur */

  // on travaille de 1 à my_N (car 0 est fantôme)
  for (i = 1; i <= my_N; i++) {
    int global_i = start_row + (i - 1); // Conversion en coordonnée globale

    for (j = 0; j < M; j++) {
      if (global_i == 0 || global_i == N - 1 || j == 0 || j == M - 1) {
        l[i][j] = 0; /* mur */
      } else {
        l[i][j] = 1; /* vide */
      }
    }
  }

  /* place <nbilots> ilots aleatoirement a l'interieur du laby */

  // On divise le travail par le nombre de processus
  int my_nbilots = nbilots / size;
  if (my_nbilots == 0 && rank == 0) my_nbilots = nbilots; // Sécurité si peu d'ilots

  for (; my_nbilots > 0; my_nbilots--) {
      // On place entre 1 et my_N
      if (my_N > 4) {
          i = (rand() % (my_N - 2)) + 1; // +1 pour éviter la ligne fantôme 0
          j = (rand() % (M - 4)) + 2;
          l[i][j] = 0;
      }
  }

#ifdef AFFICHE
  initgraph(M * (CARRE + INTER), N * (CARRE + INTER));
  for (int i = 0; i < N; i++)
    for (int j = 0; j < M; j++)
      if (l[i][j] == 0) affichecarre(i, j);
  refresh();
#endif /* AFFICHE */

  /* initialise les cases constructibles */

  // estconstructible va regarder l[i-1] (fantôme) et l[i+1] (fantôme)
  // Il faut donc échanger les fantômes AVANT de commencer
  echange_fantomes(my_N, M, l, rank, size);

  nbcons = 0;
  for (int i = 1; i <= my_N; i++) // De 1 à my_N
    for (int j = 1; j < M - 1; j++)
      // On passe my_N + 2 comme dimension totale locale
      if (l[i][j] == 1 && estconstructible(my_N + 2, M, l, i, j)) {
        l[i][j] = -1;
        nbcons++;
      }

  /* supprime quelques cases constructibles sur les bords 
  for (int i = 1; i < N - 1; i++) {
    if (l[i][1] == -1 && (rand() % PROBPASCONS) && nbcons > (CONSMIN * 2)) {
      l[i][1] = 1;
      nbcons--;
    }
    if (l[i][M - 2] == -1 && (rand() % PROBPASCONS) && nbcons > (CONSMIN * 2)) {
      l[i][M - 2] = 1;
      nbcons--;
    }
  }

  for (int j = 1; j < M - 1; j++) {
    if (l[1][j] == -1 && (rand() % PROBPASCONS) && nbcons > CONSMIN) {
      l[1][j] = 1;
      nbcons--;
    }
    if (l[N - 2][j] == -1 && (rand() % PROBPASCONS) && nbcons > CONSMIN) {
      l[N - 2][j] = 1;
      nbcons--;
    }
  }  */


  /* boucle principale de génération Distrubée */

  int total_nbcons = 1;

  while (total_nbcons > 0) {
      //  On synchronise les candidats et les fantômes
      echange_fantomes(my_N, M, l, rank, size);
      
      //  On recompte les candidats locaux (car les voisins ont pu changer les règles)
      nbcons = 0;
      for (i = 1; i <= my_N; i++) {
          for (j = 1; j < M - 1; j++) {
              if (l[i][j] == 1 && estconstructible(my_N + 2, M, l, i, j)) {
                  l[i][j] = -1; 
                  nbcons++;
              } else if (l[i][j] == -1 && !estconstructible(my_N + 2, M, l, i, j)) {
                  l[i][j] = 1; 
              } else if (l[i][j] == -1) {
                  nbcons++;
              }
          }
      }

      //  On vérifie si tout le monde a fini
      MPI_Allreduce(&nbcons, &total_nbcons, 1, MPI_INT, MPI_SUM, MPI_COMM_WORLD);
      if (total_nbcons == 0) break;

      //  Construction d'un mur
      if (nbcons > 0) {
          int r = 1 + rand() % nbcons;
          int found = 0;
          for (i = 1; i <= my_N; i++) {
              for (j = 1; j < M - 1; j++) {
                  if (l[i][j] == -1) {
                      if (--r == 0) {
                          l[i][j] = 0; // Mur posé !
                          found = 1;
                          break;
                      }
                  }
              }
              if (found) break;
          }
      }
  } 

  fin = MPI_Wtime(); /* Fin While */

  //  Rassemblement des données sur le Rank 0 
  int *l_global = NULL;
  if (rank == 0) {
      l_global = malloc(N * M * sizeof(int));
  }

  // On envoie seulement nos vraies données (l[1]...), pas les fantômes
  MPI_Gather(l[1], my_N * M, MPI_INT, 
             l_global, my_N * M, MPI_INT, 
             0, MPI_COMM_WORLD);

  //  Écriture par le Rank 0 seulement 
  if (rank == 0) {
      int f = open("laby.lab", O_WRONLY | O_CREAT, 0644);
      int x = N;
      write(f, &x, sizeof(int));
      x = M;
      write(f, &x, sizeof(int));
      write(f, l_global, N * M * sizeof(int));
      close(f);
      printf("Temps de génération : %lg s\n", fin - demarrage);

      printf("%d,%g\n", size, fin - demarrage); // N processus, Temps de génération parallel
      
      free(l_global);
  }

  free(l);
  
  MPI_Finalize(); 
  return EXIT_SUCCESS;
}