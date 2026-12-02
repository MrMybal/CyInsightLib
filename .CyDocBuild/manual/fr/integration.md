---
id: integration
title: Intégrer depuis GitHub
description: Partager un runtime entre votre application et ses bibliothèques.
section: Guides
order: 1
sourceRevision: 1
parent: welcome
---


Récupérez la bibliothèque une seule fois dans le CMake racine de l'application.
Vos bibliothèques lient toutes la même cible ; l'application possède la session
et reçoit leurs temps. Aucun runtime privé n'est construit dans chaque module.

## Récupérer depuis GitHub {#github}

Prérequis : CMake 3.21+, Git, un compilateur C++17 et un accès à
[MrMybal/CyInsightLib](https://github.com/MrMybal/CyInsightLib). Le dépôt est privé : utilisez votre gestionnaire
d'identifiants Git habituel. Gardez les identifiants hors des fichiers CMake et URL.

Placez ce bloc après `project(...)`, avant vos appels à `add_subdirectory` :

```cmake
include(FetchContent)
FetchContent_Declare(CyInsightLib
    GIT_REPOSITORY https://github.com/MrMybal/CyInsightLib.git
    GIT_TAG fc67532b4e4d4a848820e537b594ccb003ef3895
    GIT_SUBMODULES "")

function(provide_cyinsightlib)
    set(BUILD_SHARED_LIBS ON)
    set(CYINSIGHTLIB_ENABLED ON)
    set(CYINSIGHTLIB_BUILD_TESTS OFF)
    set(CYINSIGHTLIB_BUILD_EXAMPLE OFF)
    set(CYINSIGHTLIB_INSTALL OFF)
    FetchContent_MakeAvailable(CyInsightLib)
endfunction()
provide_cyinsightlib()

option(MYAPP_TRACE "Enable tracing in all application components" OFF)
add_library(MyProjectTrace INTERFACE)
target_link_libraries(MyProjectTrace INTERFACE CyInsightLib::Headers)
if(MYAPP_TRACE)
    target_link_libraries(MyProjectTrace INTERFACE CyInsightLib::CyInsightLib)
else()
    target_compile_definitions(MyProjectTrace INTERFACE CYINSIGHTLIB_ENABLED=0)
endif()
```

L'exemple fige la [révision d'intégration](https://github.com/MrMybal/CyInsightLib/commit/fc67532b4e4d4a848820e537b594ccb003ef3895) plutôt que
de suivre une branche mobile. Tous les composants utilisent la même révision.
La fonction limite la portée de `BUILD_SHARED_LIBS` et des options de CyInsightLib :
vos propres bibliothèques gardent leur choix statique/partagé. CMake télécharge
une seule copie dans le répertoire de build et la réutilise pour les composants.

Le runtime C++ ne dépend ni de Node.js, ni de CyDoc, d'Unreal ou d'un SDK graphique.

## Relier chaque composant à la cible commune {#components}

Poursuivez dans le CMake de l'application :

```cmake
add_subdirectory(MyLibraryA)
add_subdirectory(MyLibraryB)
add_executable(MyApplication main.cpp)
target_link_libraries(MyApplication PRIVATE MyLibraryA MyLibraryB MyProjectTrace)
```

Dans `MyLibraryA/CMakeLists.txt`, puis de même pour B :

```cmake
add_library(MyLibraryA SHARED LibraryA.cpp)
target_link_libraries(MyLibraryA PRIVATE MyProjectTrace)
```

`MyProjectTrace` contient les règles communes, sans binaire propre. `PRIVATE`
suffit pour des macros dans les `.cpp`. Utilisez `PUBLIC` si les en-têtes publics
contiennent des fonctions inline ou templates instrumentés (`INTERFACE` pour
une bibliothèque d'en-têtes). Compilez ces en-têtes avec un mode cohérent pour
respecter l'ODR.

Une bibliothèque distribuée séparément peut consommer un package CyInsightLib
installé. Elle doit utiliser le même runtime compatible que l'application. Ses
exports CMake publics doivent appeler `find_dependency(CyInsightLib CONFIG)` et
fournir toute cible de règles référencée. Un binaire déjà instrumenté doit être
reconstruit pour supprimer ses macros.

## Choisir le mode trace une seule fois {#modes}

```sh
cmake -S . -B build/trace -DCMAKE_BUILD_TYPE=RelWithDebInfo -DMYAPP_TRACE=ON
cmake --build build/trace
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMYAPP_TRACE=OFF
cmake --build build/release
```

ON lie le runtime aux composants instrumentés. OFF ne lie que
`CyInsightLib::Headers` : les macros disparaissent, leurs arguments ne sont pas
évalués et les binaires ne dépendent plus du runtime. Cette recette simple
récupère et configure encore la dépendance dans les deux builds ; elle ne promet
pas une première configuration sans réseau. Les caches existants ou le package
commun décrit plus bas permettent de compiler hors ligne.

Le suivi est indépendant de l'optimisation. Pour un générateur multi-configuration,
remplacez le bloc `if(MYAPP_TRACE)` par :

```cmake
target_link_libraries(MyProjectTrace INTERFACE
    "$<$<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>>:CyInsightLib::CyInsightLib>")
```

Les autres configurations utilisent les en-têtes seuls. Évitez les définitions
de mode concurrentes dans chaque bibliothèque. Gardez compilateur, ABI,
architecture, bibliothèque standard et runtime C/C++ compatibles dans le processus ;
sous Windows, alignez `/MD` ou `/MT` et les paramètres STL Debug/Release. Les
packages multi-configurations doivent fournir les variantes correspondantes.

## Un runtime par processus {#runtime}

| Composition de l'application | Choix du runtime |
|---|---|
| Un exécutable et des bibliothèques statiques | Une cible statique ou partagée commune. |
| Exécutable et DLL, plugins ou `.so` instrumentés | Un runtime partagé résolu vers le même fichier par chaque composant. |
| Plusieurs applications | Une installation de dépendance réutilisable ; une session et des buffers par processus. |

N'incorporez pas des copies statiques distinctes de CyInsightLib dans plusieurs
modules partagés. Sous Windows, déployez une seule `CyInsightLib.dll` à côté
de l'exécutable et des DLL de vos modules. Avec FetchContent, l'application
peut la copier une seule fois après l'édition de liens :

```cmake
if(WIN32 AND MYAPP_TRACE)
    add_custom_command(TARGET MyApplication POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:CyInsightLib::CyInsightLib>
        $<TARGET_FILE_DIR:MyApplication>)
endif()
```

Sous Linux, les chemins RPATH/RUNPATH ou d'installation prévus par l'application
doivent résoudre la même `libCyInsightLib.so`. Android embarque une seule `.so`
du runtime par ABI. Une installation binaire commune peut servir à plusieurs
programmes ; leur déploiement doit toujours rendre une version compatible
accessible à leur chargeur. La mémoire des sessions n'est pas partagée entre processus.

## Laisser l'application piloter la session {#session}

Les bibliothèques incluent `<CyInsightLib/Macros.hpp>` et placent `CYI_FUNCTION()`,
`CYI_SCOPE(...)`, compteurs et logs dans leur implémentation. Elles ne créent
aucune session et n'ouvrent aucun fichier. Les arguments des macros doivent
être sans effet de bord.

Ce squelette appelle vos fonctions `ReportTraceError`, `IsRunning`,
`UpdateLibraries`, `DisplayTimings`, `JoinApplicationWorkers` et `ApplicationResult` :

```cpp
#include <CyInsightLib/Macros.hpp>
#if CYINSIGHTLIB_ENABLED
#include <CyInsightLib/CyInsight.hpp>
#endif

int main() {
#if CYINSIGHTLIB_ENABLED
    cyi::Session session;
    cyi::Config config;
    config.file = "capture.cytrace";
    std::string error;
    const bool tracing = session.Start(config, error);
    if (!tracing) ReportTraceError(error);
#endif
    CYI_THREAD_NAME("Main");
    for (std::uint64_t frame = 0; IsRunning(); ++frame) {
        CYI_FRAME_BEGIN(frame);
        UpdateLibraries();
        CYI_FRAME_END();
#if CYINSIGHTLIB_ENABLED
        if (tracing) DisplayTimings(session.Read());
#endif
    }
    JoinApplicationWorkers();
#if CYINSIGHTLIB_ENABLED
    session.Stop();
#endif
    return ApplicationResult();
}
```

Le travail s'exécute même si le démarrage du suivi échoue. Une chaîne vide dans
`config.file` garde seulement le direct. `Read()` renvoie les dernières données
collectées et peut allouer ; appelez-le depuis l'éditeur ou l'overlay, hors du
travail mesuré. La collecte est asynchrone par défaut. Avec
`background_thread=false`, appelez `Pump()` depuis le code de contrôle.

L'application sérialise Start/Stop/destruction. Fermez les portées, rejoignez les
producteurs et arrêtez la session avant de décharger des modules possédant les
descriptions statiques. Ne gérez jamais une session depuis `DllMain` ou un
destructeur statique de DLL sous Windows. Le rechargement à chaud et la migration
de coroutine demandent une intégration propre.

## Installation commune et usage hors ligne facultatifs {#offline}

Pour des dépôts compilés séparément, créez une installation partagée depuis GitHub :

```sh
git clone https://github.com/MrMybal/CyInsightLib.git
cd CyInsightLib
git checkout fc67532b4e4d4a848820e537b594ccb003ef3895
cmake -S . -B build/shared -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON
cmake --build build/shared
cmake --install build/shared --prefix /chemin/deps/cyinsightlib
```

Remplacez le bloc FetchContent par `find_package(CyInsightLib 0.1.0 CONFIG REQUIRED)`
et indiquez cette installation dans `CMAKE_PREFIX_PATH`. Gardez les mêmes règles
et liens. Pour des sources locales hors ligne, CMake fournit aussi la surcharge
`FETCHCONTENT_SOURCE_DIR_CYINSIGHTLIB`. Ces solutions restent facultatives :
l'intégration principale utilise directement l'URL GitHub.

## Essayer l'exemple complet {#example}

L'[exemple à deux modules](https://github.com/MrMybal/CyInsightLib/tree/main/examples/multi_module) utilise un
package partagé installé. Après l'installation facultative ci-dessus, depuis sa copie :

```sh
cmake -S examples/multi_module -B build/modules-on -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/chemin/deps/cyinsightlib -DMULTIMODULE_TRACE=ON
cmake --build build/modules-on
ctest --test-dir build/modules-on --output-on-failure
cmake -S examples/multi_module -B build/modules-off -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/chemin/deps/cyinsightlib -DMULTIMODULE_TRACE=OFF
cmake --build build/modules-off
ctest --test-dir build/modules-off --output-on-failure
```

ON réunit les portées de l'application et des deux modules dans une session et
écrit `multi-module.cytrace`. OFF garde le même calcul sans runtime ni fichier.
Sous Windows, utilisez une invite développeur et `clang-cl` ou `cl`. Les
continuations ci-dessus sont celles d'Unix ; mettez les commandes sur une ligne
sous PowerShell.
