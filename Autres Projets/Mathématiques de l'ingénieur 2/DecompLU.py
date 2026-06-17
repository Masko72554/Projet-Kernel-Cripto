"""
Script permettant de réaliser une décomposition LU d'une matrice carrée donnée.

"""
import numpy as np

class DecompositionLU:
    seuil = 1e-10  # Seuil pour la comparaison à zéro
    def __init__(self, matrice):
        self.matrice = np.array(matrice)
        self.n = self.matrice.shape[0]

    def conditions_lu(self):
        matrice = np.array(self.matrice)
        n = self.matrice.shape[0]
        m = self.matrice.shape[1]
        if n != m:
            return False  # La matrice n'est pas carrée

        for i in range(self.n):
            if abs(self.matrice[i][i]) < self.seuil:
                return False  # Élément diagonal nul

        return True

    def lu_decomposition(self):
        n = self.matrice.shape[0]
        L = np.zeros((n, n))
        U = np.zeros((n, n))

        for i in range(n):
            L[i][i] = 1
            for j in range(i, n):
                U[i][j] = self.matrice[i][j] - sum(L[i][k] * U[k][j] for k in range(i))
            for j in range(i + 1, n):
                L[j][i] = (self.matrice[j][i] - sum(L[j][k] * U[k][i] for k in range(i))) / U[i][i]
        return L, U


def insertMatrice(matrice, N):

    for I in range(N):
        print(f"Entrez la ligne {I+1} de la matrice, les éléments séparés par des points virgules (décimales avec un point ex: 3.14) :")
        str_ligne = input()
        ligne = str_ligne.split(';')
        ligne = list(map(float, ligne))
        matrice.append(ligne)
    matriceNp =np.array(matrice)
    return matriceNp

def afficher_matrice(matrice):
    if isinstance(matrice, list):
        print("\n[Aucune matrice chargée]")
    else:
        print(f"\n[Matrice courante ({matrice.shape[0]}x{matrice.shape[1]})]")
        print(matrice)

matrice = []
LU = None

flag = True
while flag:
    afficher_matrice(matrice)
    print("\nOptions : [1] Entrer la matrice  [2] Tester l'existence d'une décomposition LU  [3] Calculer la décomposition LU  [4] Calcul de complexité  [0] Quitter")
    choix = input("Votre choix : ")
    match choix :
        case "1":
            if not isinstance(matrice, list):
                print("Une matrice a déjà été entrée, si vous en entrez une nouvelle, l'ancienne sera perdue. Voulez-vous continuer ? (o/n)")
                reponse = input()
                if reponse.lower() != 'o':
                    continue
            matrice = []
            N = int(input("Taille de la matrice (N pour une matrice NxN) : "))
            matrice = insertMatrice(matrice, N)
            LU = DecompositionLU(matrice)

        case "2":
            if LU is None:
                print("Aucune matrice chargée — utilisez l'option 1 d'abord.")
            else:
                print("Nous allons tester l'existence d'une décomposition LU pour la matrice donnée.")
                if LU.conditions_lu():
                    print("La décomposition LU existe pour cette matrice.")
                else:
                    print("La décomposition LU n'existe pas pour cette matrice.")

        case "3":
            if LU is None:
                print("Aucune matrice chargée — utilisez l'option 1 d'abord.")
            else:
                print("Début de la décomposition LU :")
                L, U = LU.lu_decomposition()
                print("Matrice L :")
                print(L)
                print("Matrice U :")
                print(U)

        case "4":
            print("Calcul de complexité")

        case "0":
            print("Au revoir")
            flag = False
