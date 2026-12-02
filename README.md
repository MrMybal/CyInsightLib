# CyInsightLib

Dépôt autonome : [MrMybal/CyInsightLib](https://github.com/MrMybal/CyInsightLib).
Le code, le collecteur, le lecteur, les exemples et les tests de ce dépôt sont
sous [licence MIT](LICENSE).

Bibliothèque C++17 autonome de suivi CPU/GPU, compteurs, valeurs, images, marques
et logs. Code original sous MIT. Aucune source Unreal, aucun SDK graphique et
aucune dépendance externe : bibliothèque standard C++ et services du système.

L'application hôte choisit si et quand elle démarre une session. Une bibliothèque
instrumentée ne démarre aucun thread et n'ouvre aucun fichier d'elle-même.

## Construire et installer sans CyInsight

Depuis un terminal avec Git, CMake, Ninja et le compilateur disponibles :

```sh
git clone https://github.com/MrMybal/CyInsightLib.git
cd CyInsightLib
cmake -S . -B build/lib -G Ninja \
  -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build/lib
ctest --test-dir build/lib --output-on-failure
cmake --install build/lib --prefix /chemin/installation
```

Sous Windows, utiliser un terminal développeur Visual Studio et
`-DCMAKE_CXX_COMPILER=clang-cl` ou `cl`. Les commandes sur plusieurs lignes
ci-dessus utilisent la syntaxe du shell Unix ; sous PowerShell, les mettre sur
une seule ligne ou utiliser son caractère de continuation.

Deux modes d'intégration :

```cmake
# Sources embarquées, ou remplacer par find_package(CyInsightLib CONFIG REQUIRED).
add_subdirectory(path/to/CyInsightLib)
target_link_libraries(MyApplication PRIVATE CyInsightLib::CyInsightLib)
# Facultatif : lecture de fichiers .cytrace, sans lier le runtime d'émission.
target_link_libraries(MyReader PRIVATE CyInsightLib::Trace)
```

Options : `CYINSIGHTLIB_ENABLED`, `CYINSIGHTLIB_BUILD_TESTS`,
`CYINSIGHTLIB_BUILD_EXAMPLE`, `CYINSIGHTLIB_BUILD_BENCHMARK`,
`CYINSIGHTLIB_INSTALL` (activée par défaut uniquement en projet racine).
La construction statique est celle par défaut. `BUILD_SHARED_LIBS=ON` produit
une DLL / bibliothèque partagée pour le runtime ; le lecteur reste statique.
Les options et flags des autres cibles du projet hôte ne sont pas modifiés.
La bibliothèque et le lecteur compilent en C++17, C++20 et C++23, y compris
avec les exceptions C++ désactivées (`-fno-exceptions` / `/EHs-c-`).

Pour un programme avec plusieurs DLL ou bibliothèques partagées instrumentées,
lier **la même instance partagée du runtime** dans chaque module. Plusieurs
copies statiques dans plusieurs modules constituent des collecteurs indépendants.
Déployer la DLL Windows à côté de l'exécutable, comme toute DLL de l'application.
L'ABI partagée C++ suppose des compilateurs, bibliothèques standard et options de
runtime compatibles ; le format de fichier ne dépend pas de cette ABI.
Ne jamais appeler `Session::Start`/`Stop` ni détruire un `Session` depuis
`DllMain` ou un destructeur statique de DLL sous Windows (*loader lock*).

## Instrumenter et lire en direct

Pour les unités de compilation qui n'utilisent que les macros d'instrumentation
(sans `Session` ni `Snapshot`), inclure `<CyInsightLib/Macros.hpp>` afin
d'éviter d'embarquer `<string>` et `<vector>`. `<CyInsightLib/CyInsight.hpp>`
inclut automatiquement `Macros.hpp` et ajoute l'API de session.

```cpp
#include <CyInsightLib/CyInsight.hpp>

// Déclarations au niveau namespace, partageables dans un en-tête.
CYI_COUNTER_DEFINE(Jobs, "Jobs completed", "items");
CYI_VALUE_DEFINE(Memory, "Memory used", "bytes", UInt64);

void Update() {
    CYI_FUNCTION();
    { CYI_SCOPE("Physics"); /* calcul */ }
    CYI_COUNTER_ADD(Jobs, 1);
    CYI_VALUE_SET(Memory, std::uint64_t(1048576));
    CYI_EVENT("Simulation ready");
    CYI_LOG(Info, "Simulation", "Update completed");
}

// Dans l'application hôte, hors du code à mesurer :
cyi::Session session;
cyi::Config config;
config.file = "capture.cytrace"; // chemin UTF-8 ; vide = lecture en direct seule
std::string error;
if (session.Start(config, error)) {
    CYI_THREAD_NAME("GameThread");
    CYI_FRAME_BEGIN(0);
    Update();
    CYI_FRAME_END();
    // Dans la boucle d'éditeur, lire les dernières données déjà collectées.
    auto latest = session.Read();
    // latest.latest_scopes, frame_scopes, frames, values, dropped, error...
    session.Stop();
}
```

La durée RAII se ferme aussi sur `return` et pendant le déroulement d'une
exception. `CYI_FUNCTION()` doit être la première instruction pour couvrir le
corps entier. Les durées sont des temps écoulés inclusifs, pas du temps CPU actif.
Les portées doivent être lexicales, imbriquées et terminées sur leur thread de
création. Une portée traversant un changement de thread ou la suspension d'une
coroutine nécessite une intégration spécifique, hors de cette version.

Les noms de portée, catégorie et métrique sont constants. Le message d'un log et
le nom d'un thread peuvent être dynamiques : ils sont copiés immédiatement.
Les arguments sont évalués une seule fois lorsqu'ils sont utilisés. Ils doivent
être sans effet de bord, car ils ne sont plus évalués lorsque le suivi est coupé.
Placer les macros de portée dans un bloc C++ avec accolades.

`Int64`, `UInt64` et `Double` sont les types de valeurs. Les compteurs utilisent
des entiers signés de 64 bits ; `CYI_COUNTER_SET` remet une valeur absolue,
`CYI_COUNTER_ADD` enregistre une variation. L'accumulation entière utilise les
64 bits modulo 2^64, sans débordement signé indéfini. Une métrique entière exige
une expression entière. Les observations numériques sont ordonnées par temps et par un numéro global
en cas d'égalité d'horloge. Cet ordre est partagé par le fichier et la lecture
en direct, y compris pour les remises à zéro depuis un autre thread. Pour
exprimer un ordre applicatif entre opérations concurrentes, synchroniser les
producteurs comme pour les données du programme.

## Logs et événements propres à l'application

```cpp
CYI_TYPE_DEFINE(AssetError, "com.myapp.asset-error", 1, "application/json",
                R"({"type":"object","properties":{"asset":{"type":"string"}}})");

void ReportAssetError() {
    // Sérialisation appartenant à l'application, réalisée avant l'émission.
    const char details[] = R"({"asset":"textures/brick","code":404})";
    CYI_LOG_DATA(Warning, "Assets", "Optional texture unavailable", AssetError,
                 cyi::Bytes{details, sizeof(details) - 1});
    CYI_EVENT_DATA("Asset result", AssetError,
                   cyi::Bytes{details, sizeof(details) - 1});
}
```

L'identité stable et la version décrivent le type de données ; `encoding` et
`schema` sont libres. JSON, texte ou une représentation binaire propre au
programme sont possibles. La bibliothèque ne dépend d'aucun sérialiseur et ne
formate aucun objet utilisateur. Les zéros dans les données binaires sont conservés.
L'application définit la représentation portable de ses données ; ne pas
transmettre directement un objet C++ contenant des pointeurs ou du padding.

Les types sont découverts automatiquement par le collecteur, sans inscription
sur le chemin producteur. Deux définitions avec la même identité et version
doivent avoir les mêmes encodage et schéma ; un conflit produit une erreur de
collecte et une perte déclarée. Pour un log, le message lisible reste séparé des
données structurées. Niveaux : `Trace`, `Debug`, `Info`, `Warning`, `Error`.

Limites par événement : 1024 octets de données pour un événement personnalisé ;
pour un log, jusqu'à 256 octets de message et 768 octets de données personnalisées.
Un message trop long est tronqué à une frontière UTF-8 et marqué. Des données
binaires trop grandes sont **rejetées entières**, jamais tronquées silencieusement.
Le nom de thread accepte jusqu'à 1024 octets. Ces bornes rendent le coût de copie
borné et suppriment toute allocation au moment de l'émission.

Les objets `Site`, `EventType`, `GpuQueue` utilisés manuellement, ainsi que leurs
chaînes, doivent rester immuables et vivants jusqu'au retour de `Stop()`.
Les macros créent des descriptions statiques. Ne pas décharger un module contenant
ces descriptions avant d'avoir arrêté et vidé la session.

## Images et GPU

Un seul thread possède les marques d'image. Les identifiants doivent être
uniques et croissants dans une session ; `UINT64_MAX` est réservé à « sans image ».
Un nouveau `CYI_FRAME_BEGIN(id)` ferme implicitement l'image précédente.
`CYI_FRAME_END()` ferme la dernière explicitement.

Une portée appartient à l'image active à son entrée, même si elle termine plus
tard. Sa durée entière est conservée. Le résultat de cette image peut être révisé
tant qu'elle reste dans l'historique ; les résultats plus anciens restent dans
la trace mais comptent dans `history_misses` pour la lecture en direct.
Les images non closes restent identifiées comme telles. Une capture arrêtée
au milieu d'une portée n'invente pas sa durée : seules les portées terminées
pendant cette session sont publiées.

```cpp
// L'appelant fournit cette calibration avant la première émission sur la file.
const cyi::GpuQueue graphics{"Graphics", true, gpu_epoch_ns, cpu_epoch_ns};
CYI_GPU_ZONE("Lighting", graphics, original_frame_id, gpu_begin_ns, gpu_end_ns);
```

`cpu_epoch_ns` est un temps renvoyé par `cyi::NowNs()` correspondant à
`gpu_epoch_ns`. Les temps GPU sont déjà convertis en nanosecondes par l'appelant.
La conversion de fréquence, les requêtes graphiques et la précision de la
calibration lui appartiennent. Une calibration ne doit pas être modifiée en
place ; créer une nouvelle description de file si nécessaire.

Sans calibration, `cyi::GpuQueue graphics{"Graphics"};` conserve les temps GPU
bruts et les durées, avec le drapeau `UnalignedGpu`. CyInsight les montre dans
le journal et ne les superpose pas à une timeline CPU inventée. Les résultats
retardés conservent l'identifiant d'image fourni.

## Collecteur, mémoire et garanties d'émission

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

## Couper les macros

Configurer avec `-DCYINSIGHTLIB_ENABLED=OFF`, ou inclure l'en-tête avec
`CYINSIGHTLIB_ENABLED=0` sans lier le runtime. L'en-tête utilise 0 par défaut ;
la cible CMake du runtime transmet la valeur configurée aux consommateurs.

Dans ce mode, macros, descriptions statiques et arguments disparaissent au
prétraitement. Le test désactivé compile et lie sans runtime, avec des arguments
faisant référence à des symboles volontairement inexistants. Les fonctions de
benchmark permettent aussi de comparer le code généré avec une référence sans
instrumentation. Les appels explicites à `Session` restent des appels explicites :
ils sont à retirer du programme si aucun collecteur n'est souhaité.

## Exemple, lecteur et validation

```sh
./build/lib/CyInsightExample ./build/lib/example.cytrace
```

L'exemple utilise deux threads, mesure des portées et fonctions, enregistre des
images, compteurs, valeurs, marques, un log JSON et des temps GPU **synthétiques**.
Il consulte aussi les statistiques pendant l'exécution puis relit son fichier.
Ouvrir `example.cytrace` dans la version de CyInsight comprenant ce lecteur.
Les GPU de l'exemple ne constituent pas une mesure matérielle.

CyInsight importe directement les portées et images dans son index paginé,
charge les compteurs sans lecteur Unreal et présente **Trace journal** :
marques, niveaux, catégories, message, type/version/encodage, schéma et octets.
Un type inconnu conserve son contenu ; aucune instruction de log n'est exécutée.
Le tri des portées utilise des passes sur disque et au plus 32 fichiers de
fusion à la fois. Les textes et contenus du journal restent sur disque.

Pour écrire un autre lecteur, utiliser `CyInsightLib::Trace` et `ReadTrace` avec
un `TraceVisitor`. L'API diffuse les définitions et événements successifs ; elle
n'impose pas de charger tout le fichier en mémoire. Voir [FORMAT.md](FORMAT.md).

Sous Android, utiliser le NDK Clang et son fichier de toolchain :

```sh
cmake -S . -B build/android -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build/android
```

Le code prévoit macOS par la voie POSIX et la bibliothèque standard ; la
compilation macOS est reportée faute de machine disponible. L'état exact des
vérifications et les mesures locales sont dans [VALIDATION.md](VALIDATION.md).
