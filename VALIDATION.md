# Validation et coût des macros

État local du 2 décembre 2026. Aucune validation macOS ni exécution sur appareil
Android n'est déduite des compilations ou des fixtures. Ces vérifications ont été
réalisées localement avant publication.

## Bibliothèque et lecteur

| Cible | Résultat vérifié |
|---|---|
| Windows x64, Clang 18.1.8 / STL MSVC 14.40 | Construction statique et DLL, tests, installation et programme consommateur : OK. |
| Windows x64, MSVC 19.40 | Construction, tests, installation et programme consommateur : OK. |
| Linux x64, Ubuntu 24.04 dans WSL2, Clang 18.1.3 | Construction statique et partagée, tests, installation et programme consommateur : OK. |
| Linux x64, GCC 13.3 | Construction, tests et installation : OK. |
| Linux Clang, AddressSanitizer + UndefinedBehaviorSanitizer | Tests et programme consommateur installé : OK, aucun signalement. |
| Linux Clang, ThreadSanitizer | Tests et programme consommateur installé : OK, aucune course signalée. |
| Android API 26, NDK 27.2.12479018 / Clang 18.0.3 | Bibliothèque, lecteur, exemple et exécutables de test compilés et liés pour `arm64-v8a`, `armeabi-v7a` et `x86_64`. |
| macOS / Apple Clang | Voie POSIX et C++ standard prévue ; compilation reportée, non vérifiée. |

Les suites couvrent notamment :

- retours anticipés, exceptions et récursion des portées ;
- plusieurs producteurs, arrêt pendant les émissions et portées traversant un redémarrage de capture ;
- ordre des ajouts/remises à zéro et dernières valeurs entre threads, file numérique bornée et pertes directes distinctes ;
- saturation d'anneau, épuisement des emplacements de threads et pertes déclarées ;
- absence d'allocation C++ au premier appel et pendant les émissions testées ;
- interception supplémentaire de `malloc`, `calloc`, `realloc` et `pthread_mutex_lock` sous Linux ;
- thread Win32 créé par `CreateThread`, préservation de `GetLastError`, d'`errno` et de l'environnement flottant des portées/marques ;
- int64/uint64 exacts, valeurs réelles, compteurs, images et historique borné ;
- types propres à l'application, versions, JSON, données avec octets nuls, schémas conflictuels, troncature UTF-8 et rejet des données trop grandes ;
- temps GPU fournis par l'appelant, calibrés et non calibrés ;
- fichiers tronqués, CRC incorrect, chunks inconnus, annulation et chemins UTF-8 ;
- erreurs de configuration et d'ouverture/écriture initiale, notamment `/dev/full` sous Linux ;
- macros coupées sans liaison avec le runtime ni évaluation des arguments.

Les intercepteurs constatent les appels des chemins exécutés ; les atomiques
sans verrou sont aussi imposées par des assertions de compilation. Ils ne
constituent pas une preuve formelle du comportement interne de chaque OS.
Le contrôle du premier accès Windows évite notamment de demander paresseusement
un état CRT à `_errno()` dans un thread natif.

## Guide et exemple avec plusieurs modules

Le [guide d'intégration](docs/Integration.md) s'appuie sur le projet exécutable
`examples/multi_module` : deux DLL / bibliothèques partagées et une application,
avec un appel de B vers A et une session créée uniquement par l'application.

- Windows x64, Clang : suites statique et partagée, **3/3 tests chacune**.
- Linux x64 / WSL, Clang : suite partagée, **3/3 tests**.
- Le test du package partagé configure, construit et exécute cet exemple dans
  deux modes : trace ON et OFF, à partir de la **même installation** du runtime.
- ON vérifie à chaque image que les portées `Application/Update`, `ModuleA/Work`
  et `ModuleB/Work` arrivent dans la session hôte sans perte déclarée ; le calcul
  retourne le même résultat attendu dans les deux modes.
- `dumpbin /DEPENDENTS` sous Windows et `readelf -d` sous Linux confirment la
  dépendance au runtime des trois binaires en mode ON et son absence en mode OFF.
  Une seule DLL du runtime est déployée dans le répertoire ON sous Windows.
- Le programme `headers_only` du package installé exécute toutes les macros
  coupées sans lier le runtime ni résoudre les symboles utilisés dans leurs
  arguments. Le mode OFF de l'exemple ne crée pas de fichier de trace.

Ce nouveau cas multi-module n'a pas été exécuté sous macOS ou Android.
La configuration multi-configuration Debug/Release décrite dans le guide et la
nouvelle matrice CI n'ont pas été exécutées dans cette validation locale.

## Intégration dans CyInsight

Les résultats de cette section concernent l'application
[CyInsights](https://github.com/MrMybal/CyInsights), maintenue séparément. Ses
sources et ses tests d'intégration ne sont pas inclus dans cette bibliothèque.

Les **33 suites de composants** du projet passent, dont les tests de timing,
compteurs, index paginé, analyses et nouvel import `.cytrace`.

Le test spécifique passe par `NativeTrace::Start` avec un chemin d'analyseur
vide : l'index paginé est construit, les relations d'imbrication restent valides,
les compteurs sont disponibles et les données de logs restent lisibles.

Le tri externe a aussi traité **2 200 001 portées** sous Linux avec une limite
de **64 fichiers ouverts** (`ulimit -n 64`). Les vérifications parcourent tous
les enregistrements et contrôlent ordre, durées, dictionnaires et clôture. Ce
nombre d'enregistrements n'est pas une limite d'acceptation du lecteur.

L'exemple final produit **393 événements**, dont 150 portées CPU, 30 zones GPU
synthétiques, 30 images et un log structuré JSON, sur deux threads. Aucune perte.
L'ouverture réelle dans l'application Windows a été vérifiée : **210 événements
de timing** (CPU + GPU + images), deux compteurs, onglet de journal et contenu
du log personnalisé. Le lecteur ne requiert pas l'analyseur Unreal.

Le schéma de fichier, les métadonnées et les données d'application sont dans
[FORMAT.md](FORMAT.md). Le journal affiche explicitement les captures incomplètes
et ne présente pas un compte de pertes inconnu comme un zéro mesuré.

## Mesures

Machine : **AMD Ryzen 9 7900X**, 12 cœurs, 24 processeurs logiques. Un seul thread
producteur. C++17, Clang 18.1.8 sous Windows (`/O2 /Ob2 /DNDEBUG`) et Clang 18.1.3
sous Linux/WSL (`-O3 -DNDEBUG`). Compilation Release sans instrumentation sanitizer.
L'affinité et les fréquences CPU ne sont pas forcées.

Pour chaque type de macro : cinq lots de chauffe, puis **101 lots de 2048 appels**.
Chaque lot est associé à une boucle de référence avec le même travail observable
(`volatile`). Les tableaux donnent le surcoût après soustraction de cette
référence, en nanosecondes par appel. Une portée comprend entrée, sortie et
émission ; une fonction utilise le même mécanisme RAII.

La session et ses buffers sont préparés avant les mesures. Le vidage des buffers
est demandé **entre** les lots, en dehors du chronométrage, pour ne pas mesurer
un chemin saturé. Le benchmark utilise un anneau de 4096 événements pour un thread,
pas les capacités par défaut. Chaque exécution active collecte 868 352 événements,
chauffe incluse ; **zéro perte de trace ou du direct, aucune observation encore en attente après Stop et aucune erreur** dans les exécutions consignées.

Coût d'émission avec collecte manuelle hors de l'intervalle chronométré :

| Macro | Windows médiane | Windows P95 | Linux/WSL médiane | Linux/WSL P95 |
|---|---:|---:|---:|---:|
| Portée complète | 59,7 ns | 66,3 ns | 45,1 ns | 51,8 ns |
| Marque ponctuelle | 33,7 ns | 35,3 ns | 22,7 ns | 26,1 ns |
| Ajout à un compteur | 37,4 ns | 41,9 ns | 25,4 ns | 28,6 ns |
| Log court déjà préparé | 34,2 ns | 36,0 ns | 29,7 ns | 34,5 ns |

Avec le thread de collecte également actif, et le même vidage entre les lots :

| Macro | Windows médiane | Windows P95 | Linux/WSL médiane | Linux/WSL P95 |
|---|---:|---:|---:|---:|
| Portée complète | 59,4 ns | 67,5 ns | 44,8 ns | 58,3 ns |
| Marque ponctuelle | 34,0 ns | 35,9 ns | 22,8 ns | 25,5 ns |
| Ajout à un compteur | 37,9 ns | 39,9 ns | 25,6 ns | 31,2 ns |
| Log court déjà préparé | 34,2 ns | 36,2 ns | 30,1 ns | 35,8 ns |

Les variations entre modes et les valeurs P95 montrent le bruit et la concurrence
du collecteur. Ces chiffres ne sont pas une borne de latence et ne prédisent pas
un débit avec beaucoup de producteurs. Le P95 porte sur les moyennes des lots,
pas sur le temps individuel de chaque appel.

Avec la sortie fichier, toujours vidée hors chronométrage, les médianes sont
respectivement **60,3 / 33,8 / 38,9 / 49,6 ns** sous Windows et
**46,9 / 27,9 / 80,4 / 102,3 ns** sous Linux/WSL. L'écriture et le calcul des
photographies coûtent du temps en plus ; **ces mesures isolent l'émission**.
Le benchmark ne mesure ni un débit disque maximal ni la charge totale de collecte.

Code compilé actif mais sans session : environ **4,2 à 5,5 ns** sous Windows et
**2,3 à 3,1 ns** sous Linux, selon la macro. Ce mode est distinct de la suppression
à la compilation.

Macros **coupées à la compilation** : **0,0 ns de surcoût mesuré**. Pour portée,
marque, compteur et log, la comparaison des objets x86-64 montre les mêmes
instructions que la référence (19 instructions de corps et de boucle), aucune
référence au runtime et aucune métadonnée d'instrumentation. La boucle elle-même
coûte encore environ 0,2 ns par itération ; ce n'est pas un coût de macro.

Les résultats bruts, scénarios, P95 et preuves assembleur sont conservés dans
[benchmarks/results-2026-12-02.json](benchmarks/results-2026-12-02.json).

Reproduire les mesures après construction avec `CYINSIGHTLIB_BUILD_BENCHMARK=ON` :

```sh
./CyInsightBenchmark
./CyInsightBenchmark --background
./CyInsightBenchmark --file benchmark.cytrace
./CyInsightBenchmark --inactive
./CyInsightBenchmarkDisabled
```

Comparer le code coupé (objets x86-64, GNU binutils sous Linux ou LLVM sous Windows) :

```sh
python3 benchmarks/verify_disabled.py \
  build/lib/CMakeFiles/CyInsightBenchmarkDisabled.dir/benchmarks/Benchmark.cpp.o \
  --objdump objdump --nm nm
```

## Ce qui reste non vérifié

- Compilation et exécution macOS / Apple Clang, reportées à la demande du propriétaire.
- Exécution Android et coût des macros sur un appareil Android.
- Requêtes GPU et calibration matérielle réelles : la bibliothèque reçoit les temps, les fixtures sont synthétiques.
- Performances avec plusieurs producteurs et scénarios propres à chaque application.
- Exécution de la nouvelle matrice GitHub Actions : elle n'a pas été vérifiée dans le cadre de cette validation locale.
