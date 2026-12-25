;;; vlm-mode.el --- Luau mode with vlm language server -*- lexical-binding: t; -*-

;; Package-Requires: ((emacs "29.1") (lua-mode "20210802"))

;;; Commentary:

;; Major mode for .luau files.  Errors, completion, hover and go to
;; definition come from `vlm-analyzer --lsp' through built-in Eglot.
;;
;;   (add-to-list 'load-path "/path/to/vlm/emacs")
;;   (require 'vlm-mode)

;;; Code:

(require 'lua-mode)
(require 'eglot)

(defgroup vlm nil
  "Luau with vlm modules."
  :group 'languages)

(defcustom vlm-analyzer-program "vlm-analyzer"
  "Name or path of the vlm-analyzer executable."
  :type 'string)

(defvar vlm-mode-syntax-table
  (let ((table (make-syntax-table lua-mode-syntax-table)))
    (modify-syntax-entry ?` "\"" table)
    table)
  "Syntax table of `vlm-mode', where backquotes are strings.")

;;;###autoload
(define-derived-mode vlm-mode lua-mode "Luau"
  "Major mode for Luau scripts and modules of vlm."
  (font-lock-add-keywords
   nil
   '(("\\_<\\(continue\\|const\\)\\_>" 1 font-lock-keyword-face)
     ("^\\s-*\\(?:\\(export\\)\\s-+\\)?\\(type\\)\\s-+\\(\\(?:\\sw\\|\\s_\\)+\\)"
      (1 font-lock-keyword-face nil t)
      (2 font-lock-keyword-face)
      (3 font-lock-type-face))
     ("\\_<require_shared\\_>" . font-lock-builtin-face)))
  (if (executable-find vlm-analyzer-program)
      (eglot-ensure)
    (message "vlm-mode: %s is not found, language server is off" vlm-analyzer-program)))

(add-to-list 'eglot-server-programs
             `(vlm-mode . ,(lambda (&rest _) (list vlm-analyzer-program "--lsp"))))

;;;###autoload
(add-to-list 'auto-mode-alist '("\\.luau\\'" . vlm-mode))

(provide 'vlm-mode)

;;; vlm-mode.el ends here
