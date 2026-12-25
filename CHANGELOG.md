# Spindeck - historique des modifications

## 1.3.1 (25 déc. 2026)
- Une taille de fenêtre changée à la main (menu Plugin Size ou coin tiré à la souris) vaut tant que la session est ouverte, même si la fenêtre est fermée puis rouverte. Elle n'est plus enregistrée : à la réouverture du projet, la fenêtre est à la taille par défaut.

## 1.3.0 (25 déc. 2026)
- La fenêtre s'ouvre tout de suite à la bonne taille : la taille par défaut choisie, jamais une autre avant.
- Une taille changée dans une fenêtre (menu Plugin Size ou coin tiré à la souris) est gardée, à la taille exacte, et enregistrée avec le projet.
- Default Size : une taille par défaut pour ce plugin (This Plugin) ou pour tous les plugins NINE HANDS | DSP (All My Plugins). Le dernier choix gagne : il s'applique à toutes les fenêtres, dans tous les projets.
- Un preset rappelé ou une annulation ne change jamais la taille d'une fenêtre.

## 1.2.9 (25 déc. 2026)
- Valeurs des réglages dans le DAW : volumes en %, EQ en dB (« Kill » en bas), filtre « Low-Pass », « Off » ou « High-Pass » avec son dosage, crossfader « A », « Center » ou « B », vitesse en % réels selon la plage choisie. Elles s'affichaient en chiffres bruts à sept décimales.
- Une valeur tapée dans le DAW est comprise telle qu'elle est affichée.

## 1.2.8 (25 déc. 2026)
- Taille par défaut de la fenêtre : elle est gardée dans tous les cas (projet rouvert, chaîne ou preset rappelé), et les fenêtres déjà ouvertes la suivent.
- Réglages communs à toutes les fenêtres (taille par défaut, couleurs, dossier de musique, MIDI Learn par défaut) : ils ne peuvent plus se perdre.
- Menus communs avec une majuscule à chaque mot.

## 1.2.7 (20 déc. 2026)
- Nom de fabricant « Nine Hands DSP » au lieu de « NINE HANDS | DSP » : REAPER range désormais le plugin dans le dossier « Nine Hands DSP » (il coupait l'ancien nom au « | » et affichait « NINE HANDS »). Les projets existants retrouvent le plugin normalement.

## 1.2.6 (20 déc. 2026)
- Application autonome : elle s'ouvre toujours dans une fenêtre Windows normale, avec sa barre de titre (Réduire / Agrandir / Fermer). Un ancien réglage plein écran (de l'époque du bouton FULL) la rouvrait en plein écran sans barre de titre, sans moyen d'en sortir : il est ignoré. Dans le DAW, le plein écran FULL est toujours rouvert comme avant.

## 1.2.5 (20 déc. 2026)
- Bibliothèque de l'éditeur du disque : + FOLDER (ou un dossier glissé dessus) ajoute un ou plusieurs dossiers de samples (sous-dossiers compris, WAV / AIFF / MP3 / FLAC / OGG), affichés en groupes repliables au-dessus de la bibliothèque musicale ; clic droit sur un dossier : replier, rescanner, afficher, retirer. Les dossiers sont gardés sur l'ordinateur.
- Couleur des sons : clic droit sur un pad ou sur un son posé (éditeur du disque, panneau SPOKES) > Colour : 8 couleurs, couleur libre (nuancier) ou automatique. La couleur d'un pad suit sur les sons posés depuis ce pad, et se voit sur le vinyle de la platine, dans l'éditeur du disque, dans CHOP et dans la liste des pads.
- Éditeur du disque, à droite : encart VINYLS avec le vinyle de la platine (nom, centre en couleur et image, nombre de sons) : NEW, SAVE, SAVE AS, DUPLICATE (la copie devient le vinyle à modifier), CENTRE COLOUR, CENTRE IMAGE, clic sur le nom pour le renommer ; liste des vinyles du dossier (clic = sur la platine, clic droit = charger, renommer, dupliquer, enregistrer par-dessus, afficher, supprimer à la corbeille) ; FOLDER... pour choisir le dossier des vinyles. Le nom, la couleur du centre et l'image sont gardés dans le vinyle et reviennent sur l'étiquette quand on le recharge (aussi depuis les banques de vinyles).
- Éditeur du disque : CHOP sous le disque ; clic sur un son de la bibliothèque = il part dans CHOP et se lit, la tête de lecture défile sur sa forme d'onde (la vue la suit) ; clic sur la forme d'onde = lecture depuis ce point ; PLAY lit la sélection ou la vue, et arrête la lecture ; la sélection se glisse sur un rayon ou sur les pads.
- Correction : l'écoute d'un chop n'est plus remplacée par le morceau choisi dans la bibliothèque.
- Éditeur du disque, encart SOUND redessiné : nom du son avec sa pastille de couleur, anneau / tour et rayon, forme d'onde du son (partie jouée en couleur, partie coupée grisée, ligne de fin, tête de lecture pendant l'écoute), longueur en rayons et en secondes ; GAIN en barre (-24 à +12 dB, repère à 0, glisser, molette par 0,5 dB, double-clic = 0 dB) ; actions en icônes : PLAY (lit / arrête), ORIGINAL (longueur d'origine, allumé quand c'est le cas), STRETCH, COLOUR (menu des couleurs), REMOVE. Sans son choisi : un petit disque et l'aide, au centre.
- Encart VINYLS redessiné : une ligne d'icônes sans cadre, NEW, SAVE, SAVE AS, COPY (dupliquer) | COLOUR (pastille à la couleur du centre), IMAGE (importer, ou remplacer / retirer ; allumé quand le centre a une image), puis la liste « IN THIS FOLDER » avec le nombre de vinyles.
- Éditeur du disque épuré : boutons sans cadre (texte seul, fond léger au survol ou quand ils sont allumés), seul BUILD & LOAD reste encadré ; plus de contour autour des listes, de CHOP, de la carte du vinyle et du son choisi (le fond suffit). Aussi dans CHOP, les pads et la bibliothèque du panneau SPOKES.

## 1.2.4 (20 déc. 2026)
- Éditeur du disque : la bibliothèque est aussi à gauche, sous les pads (clic = écoute, glisser sur un rayon ou sur les pads, double-clic ou clic droit > Add as pad = nouveau pad).
- Formes d'onde des sons (platine, éditeur du disque, carte) : forme d'onde complète, les deux alternances, centrée dans le sillon.
- Menus clic droit au design NINE HANDS | DSP (celui d'Octopus : police Poppins, icônes, en-tête avec pastille) dans tout Spindeck ; Rename... pour renommer un pad (le nom suit sur le disque), et un son posé (éditeur du disque, panneau SPOKES, platine).
- Curseur de redimensionnement : la double flèche est toujours perpendiculaire à la ligne de fin du son (elle suit le sillon), sur la platine et dans l'éditeur du disque.
- SPOKES : 6 anneaux (ou tours) par vinyle par défaut (jusqu'à 15 anneaux).
- Banques de vinyles sous BEAT, pour chaque platine : 8 banques de 4 cases (◀ BANK n ▶), communes aux deux platines et gardées sur l'ordinateur (Documents\NINE HANDS\Spindeck\Vinyls). Clic sur une case = ce vinyle (sons choisis et placés, réglages) part sur la platine, sans l'arrêter si elle joue déjà un vinyle SPOKES ; case vide = y enregistrer le vinyle de la platine (nom demandé) ; clic droit : charger, enregistrer le vinyle de la platine ici, choisir un fichier .spokes, renommer, vider. La case du vinyle chargé est allumée à la couleur de la platine.
- Étiquette du vinyle personnalisable : clic droit sur le rond central de chaque platine : titre, sous-titre, face, vitesse, masquer le texte, couleur de l'étiquette (nuancier), couleur de la platine par défaut, image importée (PNG / JPG, recadrée dans le rond), retirer l'image, réinitialiser ; gardé avec le projet.

## 1.2.3 (20 déc. 2026)
- Application autonome : plus de bouton FULL (ni d'entrée Full screen dans le menu) ; la fenêtre a ses boutons Réduire / Agrandir / Fermer comme toute fenêtre Windows, Agrandir met Spindeck en plein écran normalement (l'interface remplit la fenêtre, centrée sur le fond). Dans le DAW, FULL reste.
- Éditeur du disque : double-clic sur une platine (hors bras) pour ouvrir le vinyle SPOKES de cette platine en grand, comme l'onglet Arrange de SpokeBank : pads A-D à gauche (PULL ALL ONTO THE DIAL), disque au centre avec ses anneaux / tours, rayons numérotés (trait épais = rayon 1) et formes d'onde, anneau joué et tête de lecture de la platine ; à droite le son choisi (durée en rayons et en secondes, gain, coupé / étiré) avec PLAY, ORIGINAL LENGTH, STRETCH, GAIN - / +, REMOVE.
- Dans l'éditeur du disque : glisser un pad, un morceau de la bibliothèque ou des fichiers sur un rayon ; glisser un son pour le déplacer sur une autre ligne / case (sur un autre son : échange, Alt : copie) ; tirer la ligne blanche de fin pour raccourcir ou allonger (Maj : étirer) ; double-clic ou Espace : écouter ; Suppr ou clic droit : retirer ; ABS / REL, nombre de rayons et d'anneaux en haut ; Échap ou CLOSE pour fermer. Chaque modification met à jour le vinyle de la platine sans l'arrêter.

## 1.2.2 (20 déc. 2026)
- Application autonome publiée avec chaque version : Spindeck-Standalone-Windows.zip (Spindeck.exe) et Spindeck-Standalone-macOS.zip (Spindeck.app) dans les Releases GitHub, en plus des VST3.
- Mise à jour automatique de l'application autonome : au lancement (et par MENU > Check for updates...), Spindeck compare sa version à la dernière publiée sur GitHub ; si elle est plus récente, il propose de la télécharger, se ferme, se remplace et redémarre tout seul (droits administrateur demandés seulement si Spindeck.exe est dans un dossier protégé comme Program Files).

## 1.2.1 (20 déc. 2026)
- SPOKES : le fader de pitch n'a plus d'effet sur une piste SPOKES (on compte une distance sur le disque, pas un temps), comme dans SpokeBank.
- Formes d'onde des sons sur le vinyle, dans l'aperçu et sur la carte : l'onde part du bord intérieur du sillon et monte vers l'extérieur, chaque son a son secteur teinté et cerclé (style SpokeBank) ; la carte .png est maintenant sur fond papier clair pour l'impression.
- Panneau SPOKES : nombre de rayons affiché avec l'angle et la durée par coup (ex. 12 rayons = 30° / 150 ms ; de 2 rayons = 180° / 900 ms à 24 rayons = 15° / 75 ms).
- CHOP : bouton CUT TO PAD (la sélection devient un pad), AUTO-CUT (repère les attaques du morceau ; un clic sur un morceau le sélectionne de son attaque à sa fin et le joue), séparation grossière - VOCALS / - INSTR. / - LOW (coupe la voix, les instruments ou les basses à l'écoute et dans les pads coupés ; approximation, pas une vraie séparation de pistes).
- PADS : 4 banques A, B, C, D sous l'aperçu du disque, gardées avec le projet et dans les fichiers .spokes ; un clic écoute le pad, on le glisse sur une ligne et une case, PULL ALL ONTO THE DIAL pose tous les pads de la banque sur les rayons libres dans l'ordre ; on peut aussi y déposer des sons entiers (Explorateur ou bibliothèque) ; clic droit : changer de banque, supprimer, vider la banque.

## 1.2.0 (20 déc. 2026)
- SPOKES (option, bouton SPOKES du mixer à côté de MIX / LIBRARY) : outils de scratch et routines de battle sur le principe de SpokeBank. Un tour de disque (33 1/3 tr/min = 1,8 s) est coupé en rayons égaux (2 à 24) ; chaque son posé sur un rayon démarre pile dessus, un son long couvre plusieurs rayons.
- SPOKES ABS (scratch tool) : 1 à 15 anneaux façon disque skipless ; chaque anneau rejoue un seul tour en boucle (sillon fermé), un son est toujours au même endroit du disque, la lecture et le scratch ne sortent jamais de l'anneau. RING - / RING + (boutons PITCH - / + de l'écran et de la Discover DJ) passent à l'anneau voisin au même angle.
- SPOKES REL (battle routine) : les sons se suivent, un bloc par tour (1 à 32 tours) ; TURN - / TURN + et les touches 1-4 (platine A) / 7-0 (platine B) sautent au début d'un tour sans arrêter la lecture.
- Panneau SPOKES : platine A ou B, ABS / REL, nombre de rayons, d'anneaux ou de tours, décalage de départ (pas de 15°), MASTER OFF / -18 / -14 / -10 LUFS avec plafond à -1 dBTP, TRIM (silence de tête retiré pour que l'attaque tombe sur le rayon) ; une forme d'onde par anneau (ou par tour), découpée par les rayons numérotés, avec la tête de lecture et l'anneau joué en surbrillance : on glisse les sons sur un rayon depuis la bibliothèque (affichée dessous) ou l'Explorateur (plusieurs fichiers ou un dossier remplissent les rayons suivants), double-clic pour choisir un fichier, clic droit pour le gain (+6 à -12 dB) ou vider ; aperçu du disque ; BUILD & LOAD construit la piste et la charge sur la platine.
- Platine SPOKES : la vraie forme d'onde (tranches de 2,5 ms) est gravée sur le vinyle, un sillon par anneau (ABS) ou par tour (REL, du bord vers le centre comme un vrai disque), une couleur par son (lisible par les daltoniens), rayons numérotés ; elle tourne avec le disque et le point de lecture est sous la pointe du bras : ce qui passe sous la pointe est ce qu'on entend. Anneau ou tour en cours affiché sous l'étiquette ; SYNC sans effet (pas de BPM).
- Bras de lecture à la souris, comme sur une vraie platine : on le prend et on le pose sur un autre sillon (SPOKES : la lecture passe sur cet anneau ou ce tour au même angle du disque, en direct pendant le déplacement) ; sur un morceau normal, la pointe se pose à cet endroit du morceau. En SPOKES le bras suit tout seul l'anneau ou le tour joué.
- Longueur des sons sur le vinyle : chaque son a une poignée blanche à sa fin ; on la tire pour le raccourcir (coupé, fondu de 3 ms) ou l'allonger (au-delà de sa longueur il est étiré, la hauteur suit comme un disque ralenti) ; Maj + tirer = toujours étirer / compresser. Longueur et durée affichées pendant le réglage ; la piste est reconstruite sans arrêter la platine. Clic droit sur un son : longueur d'origine, étirement on/off, caler sur 1 ou 2 rayons, retirer.
- Placer un son où l'on veut : dans le panneau SPOKES, on attrape un son posé et on le glisse sur n'importe quelle ligne (anneau / tour) et case (rayon) ; une case déjà occupée échange les deux sons ; Alt ou Ctrl + glisser = copie. Si le vinyle est déjà sur la platine, il se met à jour sans s'arrêter (aussi pour un son ajouté, retiré ou un gain changé).
- CHOP : découpeur sous la grille. On ouvre un WAV complet (WAV..., ou on glisse un fichier ou un morceau de la bibliothèque dessus), on choisit un passage à la souris (bords réglables, molette = zoom, Maj + molette = défilement, FIT = tout voir), il est joué en pré-écoute, puis on glisse la sélection sur la ligne et la case voulues. Les chops déjà posés apparaissent en couleur sur la forme d'onde avec leur place (R1 5, T2 3...). Le fichier ouvert dans CHOP est gardé avec le projet.
- Vinyles SPOKES enregistrables : SAVE / OPEN (fichiers .spokes, dossier Documents\NINE HANDS\Spindeck\Vinyls par défaut) avec tous les sons, chops, longueurs, gains et réglages ; un .spokes glissé sur le panneau s'ouvre aussi.
- Patte de levage (finger lift) sur la coquille du bras : tige ronde gris clair qui sort de dessous la coquille côté collier, perpendiculaire au bras, avec son ombre ; on peut prendre le bras par elle.
- EXPORT WAV + MAP : fichier .wav 24 bits (ABS : chaque anneau répété 16 tours, pour un DVS ou un dubplate) et carte imprimable .png (cadran 12 h = départ, anneaux R1, R2..., légende des sons).
- Les projets SPOKES des deux platines sont enregistrés avec le projet Reaper ; une piste SPOKES chargée est reconstruite à l'ouverture.
- Version 1.2.0 = GitHub 1.1.2 + travail local 1.0.3 à 1.0.8 : grandes platines (disposition 2, mixer compact, boutons sous le mixer, bibliothèque ouverte par le bouton LIBRARY), nouveau bras / socle / levier, application autonome Spindeck.exe / Spindeck.app avec son icône, plein écran centré avec fond, petite main du mode scratch.

## 1.1.2 (18 déc. 2026)
- Fusion de GitHub 1.1.1 et du NAS 1.0.2.
- Repris de GitHub : menus du tronc commun, verrou et taille minimale de la fenêtre, Default size.
- Repris du NAS : clic droit des champs de texte au design du plugin, menu des potards à taille fixe, vu-mètres sans scintillement, taille de fenêtre gardée pour la session seulement, compilation locale sans git.

## 1.0.2 (6 déc. 2026)
- Vu-mètres : plus de scintillement. REAPER envoie l'audio par paquets : quand aucun paquet n'arrivait entre deux images, les vu-mètres retombaient puis remontaient à l'image suivante. Ils gardent maintenant la dernière valeur reçue en attendant le paquet suivant (jusqu'à ~165 ms).

## 1.0.1 (30 nov. 2026)
- Clic droit dans les champs de texte : meme menu que les autres clics droits du plugin, meme taille de fenetre et de police (avant : menu JUCE agrandi par le zoom de l'interface ou sans le design du plugin).
- Menu clic droit des potards : meme taille que les autres menus (il suivait le zoom).
- Taille de la fenetre : a chaque ouverture d'un projet, d'une chaine ou d'un preset, la fenetre s'ouvre a la taille par defaut choisie (clic droit > Plugin size > Default size). Une taille choisie pour une seule fenetre reste valable jusqu'a la fermeture de REAPER.

