---
id: collector
title: Collecte et lecture en direct
description: Configurer les buffers et lire les temps déjà collectés.
section: Guides
order: 5
sourceRevision: 1
parent: welcome
---

## Contrôler la collecte {#control}

`Start` préalloue tous les anneaux. Le premier appel de chaque thread lui
attribue un anneau disponible avec des atomiques, sans allocation et sans verrou.
Chaque anneau a un producteur ; le collecteur est son seul consommateur.
Les métadonnées, l'écriture du fichier et les statistiques sont traitées du
côté du collecteur. L'émission n'appelle aucun code utilisateur et est `noexcept`.
L'horloge utilise QPC sous Windows et `clock_gettime(CLOCK_MONOTONIC)` ailleurs.
La conversion de temps reste entière ; `errno` et `GetLastError` sont préservés.
La compilation exige des atomiques pointeur et 64 bits matériellement sans verrou.
Les handlers de signaux et la réentrance asynchrone sur un même thread ne sont
pas une interface prise en charge.

Paramètres :

| Paramètre | Défaut | Signification |
|---|---:|---|
| `max_threads` | 32 | Nombre total de threads observés pendant la session. |
| `events_per_thread` | 512 | Nombre d'emplacements dans chaque anneau d'événements. |
| `payload_bytes_per_thread` | 0 (auto) | Anneau d'octets par thread pour textes/données (0 = automatique, ~32 Kio par défaut). |
| `history_frames` | 120 | Historique d'images de la lecture en direct. |
| `live_event_capacity` | 65536 | Capacité de remise en ordre des observations numériques côté collecteur. |
| `background_thread` | `true` | Collecteur fourni, indépendant des producteurs. |
| `collect_interval_ms` | 2 | Intervalle entre deux passes ; minimum effectif 1 ms. |
| `live` | `true` | Calcul et publication des statistiques. |
| `file` | vide | Chemin de trace ; vide désactive seulement la sortie fichier. |

Le stockage d'émission par défaut occupe environ 3 Mio, selon l'ABI (les textes
et données utiles sont stockés dans un anneau d'octets séparé des en-têtes).
Les dictionnaires et les statistiques du collecteur utilisent de la mémoire
supplémentaire, hors émission. Dimensionner les anneaux et le nombre de threads
pour le programme. Les emplacements de threads ne sont pas recyclés pendant
une session ; ils sont remis à zéro à la session suivante.

Un anneau plein ou l'absence d'emplacement de thread produit une perte ; aucune
attente, croissance de buffer ou écriture disque n'est effectuée par le producteur.
Les pertes sont dans `Snapshot::dropped` et dans le pied du fichier. Une panne
d'écriture est signalée dans `Snapshot::error` ; le calcul en direct continue.
Une erreur de capture ne se propage pas dans le code mesuré. Comme toute
instrumentation, le suivi ajoute du temps et peut modifier l'ordonnancement.

`background_thread=false` laisse l'hôte appeler `Pump()` à ses points de collecte.
`Start`, `Stop`, `Pump` et la destruction sont des opérations de contrôle à
sérialiser. `Stop` ferme l'entrée, attend seulement les émissions en cours,
vide les anneaux et clôt le fichier ; il n'attend pas la fin des portées ouvertes.
Les producteurs peuvent continuer à appeler les macros après `Stop` : leurs
appels sont ignorés. Une session peut être redémarrée. Une seule session est
active par instance du runtime.

`Read()` copie une photographie cohérente, peut allouer et utilise un verrou
du côté lecteur/collecteur. Ce verrou n'est jamais pris par les producteurs.
La publication est asynchrone : `revision`, `origin_ns` et `collected_at_ns`
permettent de connaître sa fraîcheur. Les temps des photographies et du fichier
sont relatifs à `origin_ns`, qui utilise le domaine absolu de `NowNs()`.
Les observations numériques peuvent être brièvement différées pour ne pas
appliquer une ancienne remise à zéro après un ajout plus récent. La progression
est établie par des marques atomiques par producteur, sans attente côté émission.
`pending_metrics` expose les observations encore en attente ; `live_dropped`
signale un dépassement de cette file bornée, distinct des pertes de la trace.
`Stop()` termine la remise en ordre des observations conservées.
Les sommes de portées sont inclusives ; elles ne représentent pas l'utilisation
CPU d'une image. Toute perte implique des statistiques potentiellement partielles.
