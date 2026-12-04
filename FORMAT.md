# Format .cytrace, version 1.1

Code et spécification : Copyright (c) 2026 Cyberalien, MIT. Aucun type ou
protocole Unreal. Le fichier est un flux indépendant de la représentation des
structures C++, du système et du compilateur.

Tous les entiers sont little endian. Les temps sont des `u64` en nanosecondes,
relatifs à l'origine de session, sauf les temps GPU non calibrés, qui restent
dans leur propre domaine. Les valeurs flottantes sont des bits IEEE-754 binary64.
Une `string` est un `u32` de longueur en octets suivi d'UTF-8 sans terminateur.
Un bloc d'octets est un `u32` de longueur suivi des octets, avec zéros autorisés.
Les identifiants sont locaux au fichier ; 0 signifie « absent » pour les
dictionnaires. Les identifiants d'image conservent leur espace propre ;
`UINT64_MAX` signifie « sans image ».

## En-tête

| Champ | Type | Valeur |
|---|---|---|
| signature | 8 octets | ASCII `CYITR001` |
| version majeure | u16 | 1 |
| version mineure | u16 | 1 |
| taille de l'en-tête | u32 | 32, extensions futures incluses |
| origine monotone | u64 | valeur de `NowNs()` au démarrage |
| réservé | u64 | 0 |

L'origine absolue n'est pas une date UTC. Elle permet de relier des données du
même processus et domaine d'horloge ; elle ne synchronise pas deux machines.

## Chunks

Chaque chunk possède `u32 taille`, `u32 crc32`, puis son corps : `u16 type`,
`u16 flags`, données. La taille couvre le corps, sans les huit octets de préfixe.
Elle doit être comprise entre 4 et 16 Mio. Les flags valent 0 dans cette version.
Le CRC-32 IEEE couvre tout le corps : polynôme réfléchi `0xEDB88320`, registre
initial `0xFFFFFFFF`, complément final. Ce contrôle détecte des corruptions
accidentelles ; il n'est pas une authentification.

Un lecteur saute les types de chunks inconnus à partir de leur taille. Un chunk
avec des flags qu'il ne comprend pas est également sauté. Les extensions
facultatives ajoutent des chunks ; une modification incompatible change la
version majeure. Les définitions nécessaires précèdent les événements qui les
référencent. Aucune adresse ou pointeur du programme n'est écrit dans le fichier.

### Type 1 : site

Dans l'ordre : `u64 id`, `string nom`, `string fichier`, `u32 ligne`,
`string unité`, `u8 type_numérique`.

Type numérique : 0 = Int64, 1 = UInt64, 2 = Double. Il est significatif pour les
métriques. Deux sites de même nom conservent des identifiants distincts.

### Type 2 : type propre à l'application

Dans l'ordre : `u64 id`, `string identité_stable`, `u32 version`,
`string encodage`, `string schéma`.

L'identité stable et la version forment une clé, par exemple
`com.myapp.asset-error` / 1. L'encodage peut être `application/json`, `text/plain`
ou un format binaire propre au programme. Le schéma est opaque pour le lecteur
générique. Deux schémas incompatibles nécessitent deux versions ou identités.
Un type inconnu est une donnée valide, pas une erreur de lecture.

### Type 3 : file GPU

Dans l'ordre : `u64 id`, `string nom`, `u8 calibrée` (0/1),
`u64 origine_gpu_ns`, `u64 origine_cpu_ns`.

La calibration indique que les deux origines représentent le même instant.
Les événements calibrés sont déjà convertis par le producteur dans le domaine
de la session. Sans calibration, début et fin restent des temps GPU bruts et
le drapeau 2 est présent ; la durée est leur différence. Une superposition avec
le CPU n'est alors pas justifiée.

### Type 4 : événement

| Champ | Type |
|---|---|
| genre | u16 |
| flags | u16 |
| thread | u32 |
| séquence du producteur | u64 |
| site | u64 |
| type propre à l'application, facultatif | u64 |
| file GPU, facultative | u64 |
| temps | u64 |
| temps de fin | u64 |
| image | u64 |
| identité de portée sur ce thread, ou ordre numérique | u64 |
| identité de portée parente sur ce thread | u64 |
| profondeur | u32 |
| niveau | u8 |
| type numérique | u8 |
| réservé | u16 = 0 |
| bits de valeur numérique | u64 |
| message ou nom de thread | string |
| données propres à l'application | bloc d'octets |

Genres : 1 portée CPU complète, 2 variation de compteur, 3 valeur absolue de
compteur, 4 observation de valeur, 5 début d'image, 6 fin d'image,
7 marque ponctuelle, 8 nom de thread, 9 zone GPU complète, 10 log, 11 événement
propre à l'application. Un lecteur peut conserver un genre futur sans lui
attribuer de sémantique inconnue. Les champs non applicables valent zéro,
à l'exception de l'image absente qui vaut `UINT64_MAX`.

Flags : bit 0 = texte tronqué, bit 1 = domaine GPU non aligné avec le CPU.
Niveaux : 0 Trace, 1 Debug, 2 Info, 3 Warning, 4 Error.

Pour les genres 2, 3 et 4, le champ d'identité contient un numéro global
strictement croissant d'observation numérique. Trier ces observations par temps,
puis par cet ordre en cas d'égalité, avant d'appliquer les variations/remises à
zéro ou de choisir une dernière valeur. `TraceEvent::MetricOrder()` expose ce
champ. Zéro indique un ordre non fourni ; thread et séquence servent alors
uniquement de repli déterministe. Cet espace d'identité est distinct des portées.

La séquence est strictement croissante sur chaque thread. L'ordre global du
fichier est l'ordre de collecte ; il n'établit pas un ordre causal entre threads.
Une portée complète est émise à sa sortie, après ses enfants : trier par début
et profondeur pour construire une hiérarchie. Les identités parentales peuvent
manquer à cause d'une perte ; ne pas inventer leur durée.

Un log peut avoir à la fois un message lisible et des données personnalisées.
Un lecteur qui ignore le type affiche le message, la description et les octets.
Les données de la trace ne constituent jamais des commandes exécutables.

### Type 5 : clôture

Dans l'ordre : `u64 nombre_événements`, `u64 événements_perdus`,
`u64 données_rejetées_trop_grandes_ou_invalides`, `u64 fin_session_ns`.

Le nombre d'événements compte les chunks de type 4, pas les dictionnaires.
Les rejets trop grands/invalides sont inclus dans le total perdu.
La clôture doit être le dernier chunk, sans octets suivants. Une clôture valide
signifie que le fichier est fermé proprement, pas que toutes les portées du
programme se sont terminées ou qu'aucun événement n'a été perdu.

## Extensions de la version 1.1

Les chunks 1 à 5 conservent leur représentation 1.0. Les lecteurs 1.0 ignorent
les nouveaux chunks ; ils gardent les événements de type 4 mais n'affichent pas
les événements étendus. Le lecteur 1.1 accepte aussi les fichiers 1.0.

### Type 6 : attributs de site

Dans l'ordre : `u64 site`, `string catégorie`. Complète une définition de type 1.

### Type 7 : piste logique

Dans l'ordre : `u64 id`, `string nom`. Une piste représente un contexte logique,
par exemple une coroutine, distinct du thread qui l'exécute.

### Type 8 : événement étendu

Les champs du type 4, suivis de `u64 piste`, `u64 temps_suspendu_ns`.
Le genre 12 représente une exécution de piste (entrée à sortie) ; le genre 13
signale une erreur de portée ou de piste. Le bit de flags 2 indique un temps de
suspension inconnu. Pour une portée, le temps suspendu est inclus dans la durée
murale ; pour une exécution de piste, il décrit la suspension précédente.

### Type 9 : totaux des extensions

Dans l'ordre : `u64 nombre_événements_étendus`, `u64 erreurs_de_portée`.
Ce chunk précède la clôture de type 5. Le compteur de cette clôture reste limité
aux événements de type 4 ; le lecteur 1.1 y ajoute le total du type 8.

## Validation et récupération

Le lecteur vérifie tailles, sommes de contrôle, version, références de
dictionnaires, séquences, durées et nombre final. Une corruption ou un schéma
de conteneur incohérent est une erreur. La lecture peut être annulée.

En mode récupération, seule une fin absente ou un dernier chunk tronqué permet
de retourner les chunks complets précédents, avec `complete=false` et un
avertissement. Un mauvais CRC n'est pas ignoré. Sans clôture, le nombre total de
pertes reste inconnu : le champ à zéro n'est pas une preuve d'absence de pertes.
