---
id: trace
title: Ouvrir et lire les traces
description: Consommer un fichier extensible ou l’inspecter dans CyInsights.
section: Guides
order: 6
sourceRevision: 1
parent: welcome
---

## Utiliser l'enregistrement {#read}

Indiquez un chemin `.cytrace` UTF-8 dans `Config.file` au démarrage de la session.
Ouvrez le fichier terminé dans [CyInsights](https://github.com/MrMybal/CyInsights),
qui importe les portées CPU/GPU, images et compteurs, et présente un journal :
catégories, niveaux, type/version/encodage et octets du contenu personnalisé.
Un type inconnu conserve ses données. Aucun contenu de log n'est exécuté comme du code.

La [spécification du format](https://github.com/MrMybal/CyInsightLib/blob/main/FORMAT.md) décrit les chunks
binaires extensibles, dictionnaires et contenus. Les types d'application versionnés
et les chunks inconnus permettent de conserver ou ignorer ce que le lecteur ne
comprend pas. Gardez visibles l'état complet/incomplet, les pertes et les erreurs.

Pour votre propre lecteur, liez `CyInsightLib::Trace` et implémentez un
`cyi::TraceVisitor`. `cyi::ReadTrace` diffuse les définitions et événements ; il
n'exige ni runtime d'émission ni chargement de tout le fichier en mémoire.
Consultez l'[API publique](https://github.com/MrMybal/CyInsightLib/blob/main/include/CyInsightLib/Trace.hpp)
et l'[exemple fonctionnel](https://github.com/MrMybal/CyInsightLib/blob/main/examples/Example.cpp).
