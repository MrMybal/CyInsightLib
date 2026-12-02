---
id: welcome
title: CyInsightLib
description: Instrumenter vos bibliothèques et applications C++ avec un collecteur partagé.
section: Guides
order: 0
sourceRevision: 1
---

CyInsightLib est une bibliothèque d'instrumentation C++17 sous MIT. Ajoutez
des portées, compteurs, valeurs, images, noms de threads, zones GPU chronométrées
par l'appelant et logs catégorisés. Une session d'application collecte tous
les modules liés dans un fichier `.cytrace`, des statistiques en direct ou les deux.

## Commencer avec votre projet {#start}

1. [Récupérez CyInsightLib une seule fois depuis GitHub](doc:integration#github).
2. Liez l'application et ses bibliothèques à la même cible de règles.
3. [Instrumentez le travail](doc:instrumentation), puis laissez l'application démarrer la session.
4. [Consultez les temps en direct](doc:collector) ou ouvrez le fichier dans [CyInsights](https://github.com/MrMybal/CyInsights).

Le runtime utilise seulement C++ et les services système de threads/horloge.
Il n'importe ni source Unreal, ni SDK graphique, ni outillage documentaire.
L'application choisit quand le suivi démarre ; une bibliothèque instrumentée
n'ouvre aucun fichier d'elle-même.

## Lire ce manuel {#reader}

La recherche ou Ctrl+K retrouve une tâche ou un nom d'API. Dépliez l'arbre et
utilisez le sommaire de page pour naviguer. Anglais et français contiennent
les mêmes pages. Le lecteur s'ouvre directement depuis `Documentation.html`
avec son dossier `DocData/` complet, sans serveur, compte ou réseau à la lecture.
Thème, favoris et notes restent dans l'espace local du navigateur.

[Dépôt](https://github.com/MrMybal/CyInsightLib) · [Licence MIT](https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE)
