# TinyML Sound Detection — Arduino Nano 33 BLE Sense

## Description
Système de détection de sons impulsionnels (claquements, coups) basé sur un modèle TinyML CNN quantifié int8, déployé sur Arduino Nano 33 BLE Sense avec le microphone MEMS MP34DT05-A.

---

## Structure des fichiers

```
sound_detection/
├── sound_detection.ino   # Code principal Arduino
├── sound_model.h         # Modèle TFLite converti en tableau C
├── sound_model.tflite    # Modèle TFLite (référence)
└── projet_filttre.ipynb  # Notebook Python (entraînement complet)
```

---

## Matériel requis

- Arduino Nano 33 BLE Sense (ou Rev2)
- Câble USB micro-B
- PC avec Arduino IDE 2.x

---

## Installation des dépendances

### 1. Installer la carte Arduino
Dans Arduino IDE :
`Tools → Board Manager → chercher "Arduino Mbed OS Nano Boards" → Install`

### 2. Installer les librairies
Dans `Tools → Manage Libraries`, installer :

| Librairie | Auteur | Version |
|-----------|--------|---------|
| Harvard_TinyMLx | TinyMLx Authors | 1.2.4-A |
| PDM | Arduino | (incluse avec la carte) |

---

## Flasher le code sur l'Arduino

1. Ouvrir le dossier `sound_detection/` dans Arduino IDE
2. Sélectionner la carte : `Tools → Board → Arduino Nano 33 BLE Sense`
3. Sélectionner le port COM : `Tools → Port → COMx`
4. Cliquer sur **Upload** (flèche →)
5. Ouvrir le Serial Monitor à **115200 bauds**

---

## Utilisation

Une fois flashé, le système écoute en continu via le microphone PDM.

**Output Serial Monitor :**
```
 Micro PDM @ 16kHz OK
 Modèle TFLite chargé !
  En écoute...
 Détecté : clapping  (clap=0.95 knock=0.03 wind=0.02)
 Détecté : door_wood_knock  (clap=0.04 knock=0.91 wind=0.05)
```

**LED intégrée :**
- Clignote 300ms lors d'un `clapping` ou `door_wood_knock` détecté
- Reste éteinte pour le fond sonore (`wind`)

---

## Classes détectées

| Classe | Description |
|--------|-------------|
| `clapping` | Claquements de mains |
| `door_wood_knock` | Coups sur une porte |
| `wind` | Son de fond / ambiance |

---

## Paramètres du modèle

| Paramètre | Valeur |
|-----------|--------|
| Sample rate | 16 000 Hz |
| MFCC | 13 coefficients × 32 trames |
| Architecture | CNN 2D (5 955 params) |
| Format | TFLite int8 |
| Taille modèle | 11.5 KB |
| Flash utilisée | 36% (362 KB / 983 KB) |
| RAM utilisée | 38% (100 KB / 262 KB) |

---

## Ré-entraîner le modèle (optionnel)

Si vous souhaitez re-entraîner avec vos propres données :

1. Ouvrir `projet_filttre.ipynb` dans Google Colab
2. Remplacer votre token Kaggle
3. Exécuter toutes les cellules
4. Télécharger les nouveaux `sound_model.tflite` et `sound_model.h`
5. Remplacer le fichier `sound_model.h` dans le dossier Arduino et re-flasher

---

## Dépannage

| Erreur | Solution |
|--------|----------|
| `PDM init failed` | Vérifier que la carte est bien une Nano 33 BLE Sense |
| `Modèle non chargé` | Vérifier que `sound_model.h` est dans le même dossier que le .ino |
| Pas de détection | Parler près du micro, vérifier le Serial Monitor à 115200 bauds |
| Compilation error | Vérifier que Harvard_TinyMLx est installée |
