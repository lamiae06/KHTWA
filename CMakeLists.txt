
cmake_minimum_required(VERSION 3.22)

project(KHTWA LANGUAGES CXX)

# Configuration C++
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Configuration SFML statique
set(SFML_STATIC_LIBRARIES ON CACHE BOOL "Use static SFML libraries" FORCE)

# Recherche de SFML 3 avec Audio
find_package(SFML 3 COMPONENTS Graphics Window System Audio CONFIG REQUIRED)

# Définition du programme
add_executable(KHTWA
    src/main.cpp
    src/Jeu.cpp
    src/Joueur.cpp
    src/Stage.cpp
)

# Dossier des fichiers d'en-tête
target_include_directories(KHTWA PRIVATE include)

# Liaison des bibliothèques SFML
target_link_libraries(KHTWA PRIVATE
    SFML::Graphics
    SFML::Window
    SFML::System
    SFML::Audio
)

# Copie du dossier assets à côté de l'exécutable
add_custom_command(TARGET KHTWA POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:KHTWA>/assets"
)
