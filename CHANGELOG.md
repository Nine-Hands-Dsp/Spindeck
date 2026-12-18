# Spindeck - historique des modifications

## 1.1.2 (18 déc. 2026)
- Demande : « applique toutes tes recommandations » (comparatif GitHub / NAS du 18 déc.) : fusion de GitHub 1.1.1 et du NAS 1.0.2.
- Repris de GitHub : menus du tronc commun, verrou et taille minimale de la fenêtre, Default size.
- Repris du NAS : clic droit des champs de texte au design du plugin, menu des potards à taille fixe, vu-mètres sans scintillement, taille de fenêtre gardée pour la session seulement, compilation locale sans git.

## 1.0.2 (6 déc. 2026)
- Vu-mètres : plus de scintillement. REAPER envoie l'audio par paquets : quand aucun paquet n'arrivait entre deux images, les vu-mètres retombaient puis remontaient à l'image suivante. Ils gardent maintenant la dernière valeur reçue en attendant le paquet suivant (jusqu'à ~165 ms).

## 1.0.1 (30 nov. 2026)
- Clic droit dans les champs de texte : meme menu que les autres clics droits du plugin, meme taille de fenetre et de police (avant : menu JUCE agrandi par le zoom de l'interface ou sans le design du plugin).
- Menu clic droit des potards : meme taille que les autres menus (il suivait le zoom).
- Taille de la fenetre : a chaque ouverture d'un projet, d'une chaine ou d'un preset, la fenetre s'ouvre a la taille par defaut choisie (clic droit > Plugin size > Default size). Une taille choisie pour une seule fenetre reste valable jusqu'a la fermeture de REAPER.

