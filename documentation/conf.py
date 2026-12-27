project = 'Asno - Sanitize Names Only'
author = 'Daniel Couto'
release = '0.4.1'
language = 'pt_BR'
extensions = []
html_theme = 'alabaster'
html_title = project
exclude_patterns = ['_build']

def page_language(app, pagename, templatename, context, doctree):
    # English pages share one build, but must expose their actual language to
    # screen readers and browser translation tools.
    if pagename.startswith('en/'):
        context['language'] = 'en'

def setup(app):
    app.connect('html-page-context', page_language)
