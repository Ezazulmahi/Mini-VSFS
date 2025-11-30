This project is an implementation of a Mini Virtual File System (VFS) written in C, designed to simulate basic file system operations such as file creation, deletion, reading, writing, and directory management. It mimics how a real file system works internally, providing hands-on understanding of data structures, memory management, and OS-level concepts.

✔ Create Files – with name, size, and permissions
✔ Open / Close Files
✔ Read & Write Data into virtual files
✔ Delete Files from the VFS
✔ List Files stored in the virtual file system
✔ Search Files by name
✔ In-memory File System (no actual disk files used)
📁 How the VFS Works

The entire file system runs inside memory using structures such as:

Inodes

UFDT (User File Descriptor Table)

File Table

Superblock

These simulate how real operating systems handle files.

Each file contains:

File name

Actual size

File type

Permissions

Buffer pointer

Read/Write offsets

🛠 Technologies Used

C Programming Language

Standard C Libraries

Data Structures: Linked lists, arrays, buffers, file tables
